/**************************************************************************/
/*  studio_maps_page.h                                                    */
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

#include "core/object/callable_mp.h"
#include "core/templates/hash_map.h"
#include "scene/gui/box_container.h"
#include "scene/resources/texture.h"

class StudioPropPagesDialog;
class AcceptDialog;
class Button;
class CheckBox;
class ConfirmationDialog;
class EditorFileDialog;
class ItemList;
class Label;
class LineEdit;
class OptionButton;
class PopupMenu;
class ScrollContainer;
class SpinBox;
class StudioAreaActions;
class StudioDoorPicker;
class StudioFolderTree;
class StudioScene3DEditor;
class TabContainer;

// Studio > Maps: 48 px top-down RPG map editor. Edits res://maps/<map_id>.json (map settings,
// painted tile layers, painted collision, props, cast, the Player start, doors and triggers) on a
// zoomable grid canvas, with a tileset palette for picking the tile to paint. Tile layers are managed
// in the Layers popup.
class StudioMapsPage : public HBoxContainer {
	GDCLASS(StudioMapsPage, HBoxContainer);

public:
	enum EntityKind {
		KIND_CHARACTER,
		KIND_PROP,
		KIND_SPAWN, // Always exactly one entry, the Player, which edits map["start"].
		KIND_EXIT,
		KIND_TRIGGER,
		KIND_LIGHT, // Stage 4D: point lights.
		KIND_RAY, // Stage 4D: god rays.
		KIND_MAX,
	};

	// Normalizes p_map (as the Maps tab does on load) and writes it to p_path with one grid row per
	// line. Used by Create Return Door to add a door to a map that isn't open.
	static Error write_map_file(const String &p_path, const Dictionary &p_map);

private:
	enum Tool {
		TOOL_PAINT,
		TOOL_ERASE,
		TOOL_COLLISION,
		TOOL_PLACE,
		TOOL_MAX,
	};

	enum BrowseTarget {
		BROWSE_TILESET,
		BROWSE_MUSIC,
		BROWSE_PROP_TEXTURE,
	};

	static constexpr int PENDING_NONE = -1;
	static constexpr int PENDING_NEW_MAP = -2;
	static constexpr int MAX_UNDO = 30;

	// What the delete confirmation removes.
	enum DeleteTarget {
		DELETE_NONE,
		DELETE_ENTITY,
		DELETE_LAYER,
	};

	// A character's top-down sprite, from characters.json, for drawing placed cast.
	struct RpgSprite {
		Ref<Texture2D> texture;
		int columns = 3;
		int rows = 4;
	};

	// Data. `map` is the whole map file, so unknown keys survive a save. Arrays and Dictionaries
	// are shared, so editing map["layers"][i]["tiles"][y] edits `map` too.
	Dictionary map;
	String loaded_path; // Empty for a new map that hasn't been saved yet.
	bool map_open = false;
	bool dirty = false;
	Callable dirty_callback; // Tells the Studio plugin to refresh this tab's " *" marker.
	bool updating_fields = false; // Set while filling widgets from data, so change signals don't write back.
	String installment_id;
	PackedStringArray character_ids; // From res://data/characters.json, for the Cast picker.
	HashMap<String, RpgSprite> rpg_sprites; // Character ID -> RPG sheet, for drawing placed cast.
	PackedStringArray map_files; // res://maps/*.json, in list order.
	Ref<Texture2D> tileset_texture;
	Vector<Ref<Texture2D>> prop_textures; // Parallel to map["props"].
	int selected_tile = -1;
	int current_layer = 0; // Paint Tile and Erase Tile work on this layer.
	int tool = TOOL_PAINT;
	int zoom_index = 3; // 100% in ZOOM_LEVELS.
	real_t zoom = 1.0;
	int current_entity[KIND_MAX] = { -1, -1, -1, -1, -1, -1, -1 };
	int active_kind = KIND_CHARACTER;
	int pending_action = PENDING_NONE; // What to do after "Discard unsaved changes?" is confirmed.
	DeleteTarget delete_target = DELETE_NONE;
	int delete_kind = KIND_CHARACTER;
	Array door_areas; // StudioDoors::list_areas(), refreshed when an Exit popup opens.
	Callable edit_event_callback; // (event_id, legacy dialogue_id): shows the Events tab.
	Callable area_unsaved_callback; // (path) -> bool: another tab has unsaved edits to that file.

	// Drag painting.
	bool painting = false;
	int paint_collision_value = 1; // Toggle Collision drags set every cell to the first cell's new value.
	Vector2i last_painted_cell = Vector2i(-1, -1);
	Dictionary stroke_snapshot; // Taken when a stroke starts; pushed to undo on its first change.
	bool stroke_recorded = false;

	// Space + drag panning.
	bool panning = false;
	Vector2 pan_start_mouse;
	Vector2 pan_start_scroll;

	// Undo / redo snapshots of {layers, collision, width, height}.
	Vector<Dictionary> undo_stack;
	Vector<Dictionary> redo_stack;
	BrowseTarget browse_target = BROWSE_TILESET;

	// Left column: map browser (with folders, see STUDIO_SPEC.md, "Folders and sorting") and tileset palette.
	enum MapMenu {
		MAP_MENU_RENAME,
		MAP_MENU_DUPLICATE,
		MAP_MENU_DELETE,
	};
	StudioFolderTree *map_tree = nullptr;
	StudioAreaActions *area_actions = nullptr; // Rename, Duplicate and Delete.
	Button *new_map_button = nullptr;
	Label *status_label = nullptr;
	Control *palette = nullptr;
	Label *palette_label = nullptr;

	// Center column: tool bar, zoom and grid canvas.
	Button *tool_buttons[TOOL_MAX] = {};
	OptionButton *zoom_option = nullptr;
	Button *undo_button = nullptr;
	Button *redo_button = nullptr;
	Button *layers_button = nullptr;
	Label *current_layer_label = nullptr; // "Painting on: <layer>".
	ScrollContainer *canvas_scroll = nullptr;
	Control *canvas = nullptr;
	Label *readout_label = nullptr;

	// Right column: inspector, hidden until a map is open.
	Control *inspector = nullptr;
	LineEdit *id_edit = nullptr;
	LineEdit *title_edit = nullptr;
	SpinBox *chapter_spin = nullptr;
	SpinBox *width_spin = nullptr;
	SpinBox *height_spin = nullptr;
	SpinBox *tile_size_spin = nullptr;
	SpinBox *camera_zoom_spin = nullptr;
	SpinBox *camera_offset_x_spin = nullptr;
	SpinBox *camera_offset_y_spin = nullptr;
	LineEdit *tileset_edit = nullptr;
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
	LineEdit *layer_name_edit = nullptr;
	CheckBox *layer_visible_check = nullptr;

	TabContainer *entity_tabs = nullptr;
	ItemList *entity_lists[KIND_MAX] = {};
	Control *entity_field_boxes[KIND_MAX] = {}; // Inside entity_dialog; only the open kind's box is shown.
	Vector<Control *> entity_widgets[KIND_MAX]; // One widget per field, in field-spec order (nullptr for the door picker).
	Button *edit_event_button = nullptr; // In the trigger popup.
	StudioDoorPicker *door_picker = nullptr; // In the exit popup.
	AcceptDialog *entity_dialog = nullptr; // Double-click editor for one entry.
	Button *entity_delete_button = nullptr; // Red; hidden for the Player.
	EditorFileDialog *prop_file_dialog = nullptr; // Child of entity_dialog, so it can open over the popup.
	int dialog_kind = KIND_CHARACTER;

	EditorFileDialog *file_dialog = nullptr;
	ConfirmationDialog *discard_dialog = nullptr;
	// Delete confirmations (red OK): the page's (Delete key), the entity popup's and the Layers popup's,
	// since a popup can't open over another window's exclusive child.
	ConfirmationDialog *delete_dialog = nullptr;
	ConfirmationDialog *entity_delete_dialog = nullptr;
	ConfirmationDialog *layer_delete_dialog = nullptr;

	// Helpers.
	Array _get_entities(int p_kind) const;
	Dictionary _get_entity(int p_kind, int p_index) const;
	int _get_width() const;
	int _get_height() const;
	int _get_tile_size() const;
	int _get_tileset_columns() const;
	void _set_dirty(bool p_dirty);
	void _set_status(const String &p_text);
	void _load_characters();
	Array _get_layers() const;
	Dictionary _get_current_layer() const;

	// Map files.
	void _refresh_map_list();
	void _select_loaded_in_list();
	void _open_map_file(const String &p_path);
	void _create_new_map();
	void _close_map();
	void _map_list_selected(int p_index);
	void _map_list_activated(int p_index);
	void _new_map_pressed();
	void _discard_confirmed();
	bool _save_map(); // False when saving was refused; the reason is already shown.

	// Map management: folders, Rename, Duplicate and Delete.
	PackedStringArray _get_selected_map_paths() const; // The selected maps, else the open one.
	bool _is_map_unsaved(const String &p_path) const;
	void _move_maps(const PackedInt32Array &p_indices, const String &p_folder);
	void _map_menu_action(int p_id, const PackedInt32Array &p_indices);
	void _map_tree_request(const PackedInt32Array &p_indices, int p_id); // duplicate_requested / delete_requested.
	void _map_button_pressed(int p_id);
	void _area_action_done(const String &p_old_path, const String &p_new_path, const String &p_status);

	// Filling widgets from data.
	void _fill_all();
	void _fill_settings();
	void _resize_grids();
	void _update_canvas_size();
	void _reload_tileset();
	void _reload_prop_textures();
	void _rebuild_entity_list(int p_kind);
	void _select_entity(int p_kind, int p_index);
	void _fill_entity_fields(int p_kind);

	// Layers popup.
	void _open_layers_popup();
	void _rebuild_layer_list();
	void _select_layer(int p_index);
	void _layer_selected(int p_index);
	void _add_layer();
	void _remove_layer_pressed();
	void _remove_layer();
	void _move_layer(int p_direction);
	void _layer_name_changed(const String &p_text);
	void _layer_visible_toggled(bool p_pressed);

	// Undo / redo.
	Dictionary _make_snapshot() const;
	void _push_undo(const Dictionary &p_snapshot);
	void _record_undo();
	void _restore_snapshot(const Dictionary &p_snapshot);
	void _undo();
	void _redo();
	void _update_undo_buttons();

	// Map settings.
	void _id_changed(const String &p_text);
	void _title_changed(const String &p_text);
	void _tileset_changed(const String &p_text);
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
	void _settings_value_changed(double p_value);
	void _tool_selected(int p_tool);
	void _zoom_selected(int p_index);
	void _set_zoom(int p_index, const Vector2 &p_anchor, bool p_keep_anchor);

	// Cast, props, the Player, doors and triggers.
	void _entity_tab_changed(int p_tab);
	void _entity_selected(int p_index, int p_kind);
	void _add_entity(int p_kind);
	void _request_remove_entity(int p_kind);
	void _remove_entity(int p_kind);
	void _popup_delete(DeleteTarget p_target, const String &p_text);
	void _delete_confirmed();
	void _door_target_changed(const String &p_door_id);
	void _create_return_door(const Dictionary &p_area, const String &p_new_id);
	void _set_entity_field(int p_kind, int p_field, const Variant &p_value);
	void _entity_text_changed(const String &p_text, int p_kind, int p_field);
	void _entity_value_changed(double p_value, int p_kind, int p_field);
	void _entity_toggled(bool p_pressed, int p_kind, int p_field);
	void _entity_option_selected(int p_index, int p_kind, int p_field);
	void _edit_trigger_event();
	void _entity_activated(int p_index, int p_kind);
	void _entity_dialog_action(const StringName &p_action);
	void _entity_list_gui_input(const Ref<InputEvent> &p_event, int p_kind);

	// Files.
	void _browse(int p_target);
	void _file_selected(const String &p_path);

	// Palette and canvas.
	void _palette_draw();
	void _palette_gui_input(const Ref<InputEvent> &p_event);
	Vector2i _cell_at(const Vector2 &p_canvas_point) const;
	void _apply_tool(const Vector2 &p_canvas_point, bool p_first);
	void _canvas_draw();
	void _canvas_gui_input(const Ref<InputEvent> &p_event);
	void _canvas_mouse_exited();

	// Milestone 3 Part 2: a 2D Tile Map / 3D Map switch over the tab. "world": "3d" maps open in a
	// StudioScene3DEditor pointed at res://maps; the tile editor is unchanged.
	VBoxContainer *page_box = nullptr;
	Control *tile_columns = nullptr; // The 2D tile editor's three columns.
	OptionButton *world_option = nullptr;
	StudioScene3DEditor *editor_3d = nullptr;
	void _world_changed(int p_index);

protected:
	void _notification(int p_what);

public:
	void set_installment_id(const String &p_installment_id);
	// Called with (event_id, legacy dialogue_id) when a trigger's "Edit Event" is pressed.
	void set_edit_event_callback(const Callable &p_callback);
	void set_open_prop_callback(const Callable &p_callback); // The 3D editor's Edit in Prop Maker.
	// Called with (path); returns true when another tab has unsaved edits to that file.
	void set_area_unsaved_callback(const Callable &p_callback);
	// True when this tab has res://maps/... p_path open with unsaved edits.
	// Problem Checker: opens p_path (unless another file has unsaved edits here) and selects the entity
	// whose "id" is p_entity_id in the p_kind_key list ("exits", "triggers", "props"), when given.
	void reveal(const String &p_path, const String &p_kind_key, const String &p_entity_id);
	// Also true when the 3D Map view has p_path open with unsaved edits.
	bool has_unsaved_edits_to(const String &p_path) const;

	// Studio > Save All (Ctrl+S): saves this tab's open file(s) if they have unsaved edits. Returns false
	// when saving was refused (the reason is already shown); r_summary gets the status line of what was saved.
	// Covers the 2D tile map and the 3D map.
	bool save_if_dirty(String &r_summary);
	bool has_unsaved_changes() const;
	// Called with no arguments whenever the unsaved state changes.
	void set_dirty_callback(const Callable &p_callback);

	StudioMapsPage();
};
