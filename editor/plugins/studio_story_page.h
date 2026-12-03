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

class StudioPropPagesDialog;
class AcceptDialog;
class AspectRatioContainer;
class Button;
class CheckBox;
class ConfirmationDialog;
class EditorFileDialog;
class GridContainer;
class HSlider;
class HSplitContainer;
class ItemList;
class Label;
class LineEdit;
class OptionButton;
class PopupMenu;
class SpinBox;
class StudioAreaActions;
class StudioDoorPicker;
class StudioFolderTree;
class StudioScene3DEditor;
class TabContainer;

// Studio > Story: the Scene Builder. Edits res://scenes/<scene_id>.json (scene settings, parallax
// layers, mood, props, placed characters, the Player start, doors and triggers) with a 16:9 preview
// that places the selected item where you click. Layers are edited in the Layers popup.
class StudioStoryPage : public VBoxContainer {
	GDCLASS(StudioStoryPage, VBoxContainer);

public:
	enum EntityKind {
		KIND_CHARACTER,
		KIND_PROP,
		KIND_SPAWN, // Always exactly one entry, the Player, which edits scene["start"].
		KIND_EXIT,
		KIND_TRIGGER,
		KIND_LIGHT, // Stage 4D: point lights.
		KIND_RAY, // Stage 4D: god rays.
		KIND_MAX,
	};

	static constexpr int MOOD_EFFECT_COUNT = 6;

	// Normalizes p_scene (as the Story tab does on load) and writes it to p_path, tab-indented. Used by
	// Create Return Door to add a door to a scene that isn't open.
	static Error write_scene_file(const String &p_path, const Dictionary &p_scene);

private:
	enum BrowseTarget {
		BROWSE_MUSIC,
		BROWSE_LAYER_TEXTURE,
		BROWSE_PROP_TEXTURE,
	};

	// What a left-click on the preview moves (a page setting, not saved).
	enum ClickTarget {
		CLICK_ENTITY, // The selected item of the active Cast / Props / Spawns / Exits / Triggers tab.
		CLICK_LAYER, // The selected layer's offset_x / offset_y.
	};

	// What the delete confirmation removes.
	enum DeleteTarget {
		DELETE_NONE,
		DELETE_ENTITY,
		DELETE_LAYER,
	};

	static constexpr int PENDING_NONE = -1;
	static constexpr int PENDING_NEW_SCENE = -2;
	static constexpr int MAX_UNDO = 30;
	static constexpr uint64_t UNDO_MERGE_MSEC = 1000; // Edits to the same field this close together are one undo step.

	// Data. `scene` is the whole scene file, so unknown keys survive a save. Arrays and
	// Dictionaries are shared, so editing an entry of scene["layers"] edits `scene` too.
	Dictionary scene;
	String loaded_path; // Empty for a new scene that hasn't been saved yet.
	bool scene_open = false;
	bool dirty = false;
	Callable dirty_callback; // Tells the Studio plugin to refresh this tab's " *" marker.
	bool updating_fields = false; // Set while filling widgets from data, so change signals don't write back.
	String installment_id;
	PackedStringArray character_ids; // From res://data/characters.json, for the Cast picker.
	PackedStringArray scene_files; // res://scenes/*.json, in list order.
	Vector<Ref<Texture2D>> layer_textures; // Parallel to scene["layers"].
	Vector<Ref<Texture2D>> prop_textures; // Parallel to scene["props"].
	int current_layer = -1;
	int current_entity[KIND_MAX] = { -1, -1, -1, -1, -1, -1, -1 };
	int active_kind = KIND_CHARACTER;
	real_t camera_x = 0;
	int click_target = CLICK_ENTITY;
	int pending_action = PENDING_NONE; // What to do after "Discard unsaved changes?" is confirmed.
	DeleteTarget delete_target = DELETE_NONE;
	Array mood_presets; // StudioDatabasePage::list_mood_presets(), reloaded when the tab is shown.

	// Canvas right-click menu.
	enum CanvasAction {
		CANVAS_COPY,
		CANVAS_PASTE,
		CANVAS_DELETE,
	};
	PopupMenu *canvas_menu = nullptr;
	int menu_kind = -1; // The kind and index of the item under the right-click, or -1.
	int menu_index = -1;
	Vector2i menu_point; // The right-clicked point, in scene pixels.
	Dictionary canvas_clipboard; // A copied Cast member, prop, door or trigger.
	int clipboard_kind = -1;
	int delete_kind = KIND_CHARACTER;
	Array door_areas; // StudioDoors::list_areas(), refreshed when an Exit popup opens.

	// Undo / redo: whole-scene snapshots. `committed` is the scene as of the last recorded change.
	Vector<Dictionary> undo_stack;
	Vector<Dictionary> redo_stack;
	Dictionary committed;
	uint64_t last_change_msec = 0;
	ObjectID last_change_source; // The focused control of the last change, for merging typing and drags.

	HSplitContainer *scene_builder = nullptr; // The three columns.
	// Milestone 2: the tab is "Side Scroll". A 2D / 3D switch above the builder shows either the 2D Scene
	// Builder or the 3D diorama editor (scenes with "world": "3d").
	OptionButton *world_option = nullptr;
	StudioScene3DEditor *editor_3d = nullptr;
	void _world_changed(int p_index);
	Callable edit_event_callback; // (event_id, legacy dialogue_id): shows the Events tab.
	Callable area_unsaved_callback; // (path) -> bool: another tab has unsaved edits to that file.

	// Left column: scene browser, with folders (see STUDIO_SPEC.md, "Folders and sorting").
	enum SceneMenu {
		SCENE_MENU_RENAME,
		SCENE_MENU_DUPLICATE,
		SCENE_MENU_DELETE,
	};
	StudioFolderTree *scene_tree = nullptr;
	StudioAreaActions *area_actions = nullptr; // Rename, Duplicate and Delete.
	Button *new_scene_button = nullptr;
	Button *rename_scene_button = nullptr;
	Button *duplicate_scene_button = nullptr;
	Button *delete_scene_button = nullptr;
	Label *status_label = nullptr;

	// Center column: tool bar and 16:9 preview.
	Button *layers_button = nullptr;
	Button *undo_button = nullptr;
	Button *redo_button = nullptr;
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
	SpinBox *player_size_spin = nullptr;
	SpinBox *camera_zoom_spin = nullptr;
	SpinBox *camera_offset_y_spin = nullptr;
	LineEdit *music_edit = nullptr;
	OptionButton *music_pick_option = nullptr; // Stage 4D Part 2: Database Music entries (fills music_edit).
	void _fill_music_picker();
	void _music_picked(int p_index);

	// Layers popup.
	AcceptDialog *layers_dialog = nullptr;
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
	Control *entity_field_boxes[KIND_MAX] = {}; // Inside entity_dialog; only the open kind's box is shown.
	Vector<Control *> entity_widgets[KIND_MAX]; // One widget per field, in field-spec order (nullptr for the door picker).
	Button *edit_event_button = nullptr; // In the trigger popup.
	StudioDoorPicker *door_picker = nullptr; // In the exit popup.
	AcceptDialog *entity_dialog = nullptr; // Double-click editor for one entry.
	Button *entity_delete_button = nullptr; // Red; hidden for the Player.
	EditorFileDialog *prop_file_dialog = nullptr; // Child of entity_dialog, so it can open over the popup.
	EditorFileDialog *layer_file_dialog = nullptr; // Child of layers_dialog.
	int dialog_kind = KIND_CHARACTER;

	EditorFileDialog *file_dialog = nullptr;
	BrowseTarget browse_target = BROWSE_MUSIC;
	ConfirmationDialog *discard_dialog = nullptr;
	// Delete confirmations (red OK). Each popup has its own, since a popup can't open over another
	// window's exclusive child: the page's (Delete key), the entity popup's and the Layers popup's.
	ConfirmationDialog *delete_dialog = nullptr;
	ConfirmationDialog *entity_delete_dialog = nullptr;
	ConfirmationDialog *layer_delete_dialog = nullptr;

	// Helpers.
	Array _get_entities(int p_kind) const;
	Dictionary _get_entity(int p_kind, int p_index) const;
	Dictionary _get_current_layer() const;
	int _get_width() const;
	int _get_floor_y() const;
	void _set_dirty(bool p_dirty);
	void _scene_changed(); // Marks the scene edited and records an undo step.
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
	void _scene_list_activated(int p_index);
	void _new_scene_pressed();
	void _discard_confirmed();
	bool _save_scene(); // False when saving was refused; the reason is already shown.

	// Scene management: folders, Rename, Duplicate and Delete.
	PackedStringArray _get_selected_scene_paths() const; // The selected scenes, else the open one.
	bool _is_scene_unsaved(const String &p_path) const;
	void _move_scenes(const PackedInt32Array &p_indices, const String &p_folder);
	void _scene_menu_action(int p_id, const PackedInt32Array &p_indices);
	void _scene_tree_request(const PackedInt32Array &p_indices, int p_id); // duplicate_requested / delete_requested.
	void _scene_button_pressed(int p_id);
	void _area_action_done(const String &p_old_path, const String &p_new_path, const String &p_status);

	// Filling widgets from data.
	void _fill_all();
	void _refill_keeping_selection();
	void _fill_scene_fields();
	void _update_camera_range();
	void _rebuild_layer_list();
	void _select_layer(int p_index);
	void _fill_layer_fields();
	void _reload_layer_textures();
	void _reload_prop_textures();
	void _fill_mood_fields();
	void _rebuild_mood_options(const String &p_current);
	void _rebuild_entity_list(int p_kind);
	void _select_entity(int p_kind, int p_index);
	void _fill_entity_fields(int p_kind);

	// Undo / redo.
	void _reset_undo();
	void _undo();
	void _redo();
	void _update_undo_buttons();

	// Scene and audio fields.
	void _id_changed(const String &p_text);
	void _title_changed(const String &p_text);
	void _music_changed(const String &p_text);
	// Stage 4D Part 1: hover nameplates, atmosphere, lights and god rays.
	Dictionary character_names; // Character ID -> Display Name, for cast nameplates.
	Vector2 hover_point; // The mouse over the canvas (canvas pixels), while hover_inside.
	bool hover_inside = false;
	Control *atmosphere_overlay = nullptr; // Blur / Heat Shimmer / Film Grain preview (StudioFx).
	SpinBox *atmosphere_spins[3] = {}; // atmo_blur, atmo_heat, atmo_grain.
	Rect2 _get_entity_canvas_rect(int p_kind, int p_index) const;
	String _entity_display_name(int p_kind, const Dictionary &p_entity) const;
	void _draw_nameplates();
	void _draw_lights_and_rays(bool p_markers);
	Control *ray_fx_layer = nullptr; // Shader-drawn god rays over the canvas (StudioFx::add_light_layer).
	Control *light_fx_layer = nullptr; // Shader-drawn point lights over the canvas.
	void _draw_fx_layer(bool p_rays);
	void _fill_atmosphere_fields();
	void _atmosphere_changed(double p_value);
	void _entity_color_changed(const Color &p_color, int p_kind, int p_field);
	// Camera safe-area and perspective guides (editor-only; kept in the project's editor settings).
	CheckBox *guides_check = nullptr;
	SpinBox *horizon_spin = nullptr;
	void _guides_changed();
	void _draw_camera_guides(real_t p_scale);
	// Prop NPCs and State Pages (Stage 4C.5 Part 3, see STUDIO_SPEC.md, "Prop NPCs and State Pages").
	Array npc_presets; // StudioNpc::load_presets(), for prop NPCs' idle frames.
	Dictionary switch_defaults; // flags.json defaults, so the canvas shows each prop's active page.
	Button *prop_pages_button = nullptr; // In the prop popup.
	StudioPropPagesDialog *prop_pages_dialog = nullptr;
	Ref<Texture2D> _make_prop_texture(const Dictionary &p_prop) const;
	void _update_prop_rows();
	void _edit_prop_pages();
	void _prop_pages_done(const Array &p_pages);
	// Ambience Crowd (Stage 4C.5, see STUDIO_SPEC.md, "Ambience crowds"): ambience_pool, the density and
	// spawn timer ranges and behavior (Stage 4D Part 2), ambience_switch and ambience_state, kept only
	// while a pool is chosen. An older single ambience_density loads as both ends of the range.
	OptionButton *ambience_pool_option = nullptr;
	SpinBox *ambience_density_min_spin = nullptr;
	SpinBox *ambience_density_max_spin = nullptr;
	SpinBox *ambience_spawn_min_spin = nullptr;
	SpinBox *ambience_spawn_max_spin = nullptr;
	OptionButton *ambience_behavior_option = nullptr;
	// Prop Library (Stage 4D Part 2): Props > Place from Library...
	Button *library_button = nullptr;
	PopupMenu *library_menu = nullptr;
	Array library_props; // StudioDatabasePage::list_entries(REG_PROPS), as listed in library_menu.
	void _open_prop_library();
	void _library_prop_picked(int p_id);
	OptionButton *ambience_switch_option = nullptr;
	OptionButton *ambience_state_option = nullptr;
	void _fill_ambience_fields();
	void _ambience_changed();
	void _scene_value_changed(double p_value);
	void _camera_changed(double p_value);

	// Layers popup.
	void _open_layers_popup();
	void _layer_selected(int p_index);
	void _add_layer();
	void _remove_layer_pressed();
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

	// Cast, props, the Player, doors and triggers.
	void _entity_tab_changed(int p_tab);
	void _entity_selected(int p_index, int p_kind);
	void _add_entity(int p_kind);
	void _request_remove_entity(int p_kind);
	void _remove_entity(int p_kind);
	void _set_entity_field(int p_kind, int p_field, const Variant &p_value);
	void _entity_text_changed(const String &p_text, int p_kind, int p_field);
	void _entity_value_changed(double p_value, int p_kind, int p_field);
	void _entity_toggled(bool p_pressed, int p_kind, int p_field);
	void _entity_option_selected(int p_index, int p_kind, int p_field);
	void _entity_activated(int p_index, int p_kind);
	void _entity_dialog_action(const StringName &p_action);
	void _entity_list_gui_input(const Ref<InputEvent> &p_event, int p_kind);
	void _popup_delete(DeleteTarget p_target, const String &p_text);
	void _delete_confirmed();
	ObjectID _get_focus_source() const;
	void _edit_trigger_event();
	void _door_target_changed(const String &p_door_id);
	void _create_return_door(const Dictionary &p_area, const String &p_new_id);

	// Files.
	void _browse(int p_target);
	void _file_selected(const String &p_path);

	// Preview.
	Rect2 _get_layer_rect(int p_index) const;
	bool _is_full_screen_layer(int p_index) const;
	Rect2 _get_prop_rect(int p_index) const;
	void _canvas_draw();
	void _draw_layers(bool p_in_front, real_t p_scale);
	void _draw_props(bool p_in_front, real_t p_scale);
	void _canvas_gui_input(const Ref<InputEvent> &p_event);
	void _canvas_mouse_exited();
	void _click_target_selected(int p_index);
	bool _hit_test(const Vector2 &p_canvas_point, int &r_kind, int &r_index) const;
	void _open_canvas_menu(const Vector2 &p_canvas_point, const Vector2 &p_screen_point);
	void _canvas_menu_id_pressed(int p_id);
	String _unique_paste_id(int p_kind, const String &p_base) const;

protected:
	void _notification(int p_what);
	virtual void shortcut_input(const Ref<InputEvent> &p_event) override;

public:
	void set_installment_id(const String &p_installment_id);
	// Called with (event_id, legacy dialogue_id) when a trigger's "Edit Event" is pressed.
	void set_edit_event_callback(const Callable &p_callback);
	void set_open_prop_callback(const Callable &p_callback); // The 3D editor's Edit in Prop Maker.
	// Called with (path); returns true when another tab has unsaved edits to that file.
	void set_area_unsaved_callback(const Callable &p_callback);
	// True when this tab has res://scenes/... p_path open with unsaved edits.
	// Problem Checker: opens p_path (unless another file has unsaved edits here) and selects the entity
	// whose "id" is p_entity_id in the p_kind_key list ("exits", "triggers", "props"), when given.
	void reveal(const String &p_path, const String &p_kind_key, const String &p_entity_id);
	bool has_unsaved_edits_to(const String &p_path) const;

	// Studio > Save All (Ctrl+S): saves this tab's open file(s) if they have unsaved edits. Returns false
	// when saving was refused (the reason is already shown); r_summary gets the status line of what was saved.
	bool save_if_dirty(String &r_summary);
	bool has_unsaved_changes() const;
	// Called with no arguments whenever the unsaved state changes.
	void set_dirty_callback(const Callable &p_callback);

	StudioStoryPage();
};
