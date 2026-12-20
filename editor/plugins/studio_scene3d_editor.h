/**************************************************************************/
/*  studio_scene3d_editor.h                                               */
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

#include "core/math/aabb.h"
#include "core/math/plane.h"
#include "core/math/vector2i.h"
#include "editor/plugins/studio_gizmo_3d.h"
#include "editor/plugins/studio_weather_3d.h"
#include "scene/gui/box_container.h"

class AspectRatioContainer;
class Button;
class CheckBox;
class StudioScene3DEnvPanel;
class StudioScene3DFoliagePanel;
class StudioScene3DTerrainPanel;
class ConfirmationDialog;
class EditorFileDialog;
class GridContainer;
class ItemList;
class HBoxContainer;
class StudioDockCanvas;
class StudioDockWindow;
class StudioAreaActions;
class StudioFolderTree;
class StudioSnapChoice;
class StudioTilePalette;
class Label;
class LineEdit;
class MenuButton;
class MeshInstance3D;
class OptionButton;
class PopupMenu;
class StudioEventPicker;
class StudioInlinePropDialog;
class StudioPropViewport;
class Tree;
class TreeItem;

// Studio > Side Scroll, 3D scenes (Milestone 2, see STUDIO_SPEC.md, "Side Scroll 3D scenes"): the diorama
// editor for res://scenes/<id>.json files with "world": "3d". A 3D viewport with the shared Select / Move /
// Scale / Rotate gizmo, multi-selection (Shift+click, box select), a right-click and "+ Add" menu (props
// from res://props, sprites, NPCs, the player spawn, triggers, lights and Camera Angle Markers), Camera
// Mode (renders through the scene camera or the selected marker) and Free Roam Mode (the fly camera, with
// the scene camera and markers drawn as frustum gizmos).
class StudioScene3DEditor : public VBoxContainer, public StudioGizmo3D::Host {
	GDCLASS(StudioScene3DEditor, VBoxContainer);

	enum SelectionType {
		SEL_NONE,
		SEL_OBJECT,
		SEL_LIGHT,
		SEL_MARKER,
		SEL_CAMERA,
	};

	enum Target {
		T_SCENE,
		T_ENV,
		T_FOG,
		T_ITEM,
		T_FLOOR, // The scene's "floor_texture".
		T_SKY, // environment.sky (the gradient sky).
		T_GLOW, // environment.glow.
		T_SSAO, // environment.ssao.
		T_SSIL, // environment.ssil.
	};

	enum FieldType {
		F_TEXT,
		F_NUMBER,
		F_INT,
		F_BOOL,
		F_COLOR,
		F_OPTION,
		F_VEC3,
		F_PATH,
		F_EVENT, // Milestone 3 QoL: an event ID, with Select Event... (StudioEventPicker).
		F_CHOICE, // Phase 2: a dropdown filled from the project (switches, NPC pools, mood presets).
		F_VEC2, // Width and depth (or height): tile sizes and the floor texture's extent.
	};

	// The area browser's right-click and button actions.
	enum AreaAction {
		AREA_RENAME = 1,
		AREA_DUPLICATE,
		AREA_DELETE,
		AREA_SET_START,
	};

	// Add / context menu item IDs.
	enum MenuId {
		MENU_ADD_PROP,
		MENU_ADD_SPRITE, // Add Media > Static Image.
		MENU_ADD_SPRITE_MEDIA, // Add Media > Sprite Media.
		MENU_ADD_NPC,
		MENU_ADD_SPAWN,
		MENU_ADD_TRIGGER,
		MENU_ADD_MARKER,
		MENU_LIGHT_SUN,
		MENU_LIGHT_OMNI,
		MENU_LIGHT_SPOT,
		MENU_CAMERA_FROM_VIEW,
		MENU_FOCUS,
		MENU_SNAP,
		MENU_DUPLICATE,
		MENU_COPY,
		MENU_PASTE,
		MENU_DELETE,
		MENU_ADD_INLINE_PROP, // Phase 2.
		MENU_ADD_CROWD,
		MENU_ADD_PROBE, // Reflection probe.
		MENU_ADD_DECAL,
		MENU_ADD_SCATTER,
		MENU_ADD_TERRAIN,
		MENU_LOCK,
		MENU_UNLOCK,
		MENU_UNLOCK_ALL,
		MENU_NEW_FOLDER,
		MENU_GROUP,
		MENU_UNGROUP,
		MENU_RENAME,
	};

	struct FieldWidget {
		Label *label = nullptr;
		Control *row = nullptr; // The control, or the HBox holding it.
		Control *widgets[3] = {};
		PackedStringArray option_values;
	};

	// Data. scene is the whole 3D scene file; undo snapshots are deep copies.
	Dictionary scene;
	String loaded_path;
	String disk_md5; // loaded_path as this editor last read or wrote it; "" for a file not on disk yet.
	ConfirmationDialog *conflict_dialog = nullptr; // Save over a file that changed outside: built when first needed.
	bool _changed_on_disk(const String &p_path) const;
	void _show_conflict();
	void _conflict_overwrite();
	void _conflict_action(const String &p_action);
	// Milestone 3 Part 2: res://scenes (Side Scroll) or res://maps (Maps' 3D view), and "scene" or "map".
	String area_folder = "res://scenes";
	StudioDockCanvas *dock_canvas = nullptr;
	String area_kind = "scene";
	// Problem Checker: the object or marker to select once the pending file opens.
	String pending_reveal_kind;
	String pending_reveal_id;
	bool scene_open = false;
	bool dirty = false;
	Callable dirty_callback;
	bool updating = false;
	bool updating_tree = false;
	bool tiles_section_collapsed = true; // The hierarchy's Tiles section; editor-only, never saved.
	String installment_id;
	// The selection: (SelectionType, index) pairs. sel_type / sel_index are the primary item (the last one
	// picked), which the gizmo sits on and the inspector edits.
	Vector<Vector2i> selection;
	SelectionType sel_type = SEL_NONE;
	int sel_index = -1;
	bool camera_mode = false;
	// What Camera Mode looks through: "" for the scene camera, else a Camera Angle Marker ID. Only selecting
	// the camera or a marker changes it, so objects can be picked and edited from a marker's view.
	String camera_target_id;
	// A plain click in the hierarchy, applied after the Tree has finished its own selection changes.
	Array tree_click_meta;
	bool tree_click_pending = false;
	Vector<Dictionary> undo_stack;
	Vector<Dictionary> redo_stack;
	String last_undo_key;
	uint64_t last_undo_ticks = 0;
	Array clipboard; // [{type, item}], copied items.
	String pending_open_path;
	bool pending_new = false;
	PackedStringArray prop_files; // The prop picker's props, parallel to prop_list.
	int path_field = -1;
	PackedStringArray area_files; // The area browser's files, parallel to area_tree's entries.
	String selected_folder; // The hierarchy folder whose row is selected, if any.
	String rename_folder_id; // What the rename dialog renames: this folder, else rename_target.
	Vector2i rename_target;
	// Tile stamping: one press-drag-release stroke is one undo step.
	bool stroke_active = false;
	bool stroke_erasing = false;
	bool stroke_pushed = false;
	Plane stroke_plane; // The floor, or the wall being built.
	Dictionary stroke_tile; // The palette's tile fields.
	mutable Dictionary bounds_cache; // Object bounds by prop / texture, cleared when the view is shown.
	mutable uint64_t bounds_generation = 0; // StudioPropBuilder's cache generation bounds_cache was filled at.
	bool drag_rebuild_pending = false; // A gizmo drag moved nodes in place: rebuild when it ends.
	// The undo step for a gizmo drag is pushed only once the drag changes something.
	bool drag_active = false;
	bool drag_undo_pending = false;
	Dictionary drag_undo_snapshot;
	// SHIKA_EDITOR_TIMING=1: the time until the second frame drawn after a rebuild.
	uint64_t timing_frame_start = 0;
	int timing_frames_left = 0;
	const char *timing_frame_caller = "";
	Callable timing_drawn; // Reused: a second callable_mp() of this method may not compare equal.
	void _timing_frame_drawn();
	// The scene and prop cache generation the world on screen shows, for _try_update_changed().
	Dictionary built_scene;
	uint64_t built_generation = 0;
	// Moves the nodes of static props whose transform alone changed. False: a full rebuild is needed.
	bool _try_update_changed(const char *p_caller = __builtin_FUNCTION());

	// Group gizmo drags: the selection as it was when the drag began.
	Vector<Dictionary> group_start_items;
	StudioGizmo3D::State group_start_state;

	// Box select.
	bool marquee_pending = false;
	bool marquee_active = false;
	bool marquee_additive = false;
	Point2 marquee_from;
	Point2 marquee_to;
	Control *marquee_overlay = nullptr;

	// Where the next added item goes (the right-clicked ground point), else the middle of the view.
	bool has_place_point = false;
	Vector3 place_point;

	// Left column.
	StudioFolderTree *area_tree = nullptr;
	StudioAreaActions *area_actions = nullptr;
	Label *list_heading = nullptr;
	Button *new_area_button = nullptr;
	Button *convert_button = nullptr;
	Button *rename_area_button = nullptr;
	Button *duplicate_area_button = nullptr;
	Button *delete_area_button = nullptr;
	Tree *item_tree = nullptr;
	ConfirmationDialog *rename_dialog = nullptr;
	LineEdit *rename_edit = nullptr;

	// Center.
	Label *status_label = nullptr;
	StudioPropViewport *viewport = nullptr;
	StudioWeather3D weather_fx; // The scene's starting weather, previewed in the viewport.
	Control *viewport_host = nullptr;
	AspectRatioContainer *aspect = nullptr;
	Button *camera_mode_button = nullptr;
	Button *free_roam_button = nullptr;
	MenuButton *add_menu_button = nullptr;
	Button *mode_buttons[4] = {}; // By StudioGizmo3D::Mode: Move, Scale, Rotate, Select.
	StudioSnapChoice *grid_snap = nullptr;
	StudioSnapChoice *rotation_snap = nullptr;
	Button *tile_stamp_button = nullptr;
	// Lock Tiles: viewport clicks and box selects pass through tile_3d objects (the hierarchy still selects
	// them). Bypassed while Tile Stamp is on. Remembered per project.
	Button *lock_tiles_button = nullptr;
	Button *palette_fold_button = nullptr;
	Control *palette_frame = nullptr;
	StudioTilePalette *tile_palette = nullptr;
	Control *tile_tools = nullptr; // Under a selected tile.
	Button *apply_tile_button = nullptr;
	Button *undo_button = nullptr;
	Button *redo_button = nullptr;
	StudioGizmo3D gizmo;
	MeshInstance3D *selection_box = nullptr;
	PopupMenu *context_menu = nullptr;
	// Outlines (selection box, trigger wireframes, light icons, camera / marker frustums): the user's toggle
	// (backtick), and 3D Viewport Fullscreen (F), which hides them without touching the toggle.
	bool outlines_enabled = true;
	bool viewport_fullscreen = false;
	bool fullscreen_was_maximized = false;
	StudioDockWindow *viewport_window = nullptr;
	void _apply_outline_visibility();
	void _set_outlines_enabled(bool p_enabled);
	void _set_viewport_fullscreen(bool p_fullscreen);

	// Right column.
	Control *inspector = nullptr;
	Vector<FieldWidget> field_widgets;
	GridContainer *scene_grid = nullptr;
	GridContainer *environment_grid = nullptr;
	GridContainer *item_grid = nullptr;
	Label *item_heading = nullptr;
	Button *scene_fold_button = nullptr;
	Button *environment_fold_button = nullptr;
	Control *scene_frame = nullptr;
	Control *environment_frame = nullptr;
	// Lighting presets (StudioLightingPresets), at the top of Environment & Fog. preset_ids is parallel to
	// preset_option's items.
	OptionButton *preset_option = nullptr;
	PackedStringArray preset_ids;
	Button *preset_apply_button = nullptr;
	Button *preset_overwrite_button = nullptr;
	Button *preset_rename_button = nullptr;
	Button *preset_delete_button = nullptr;
	ConfirmationDialog *preset_name_dialog = nullptr; // Save Current as Preset... and Rename...
	LineEdit *preset_name_edit = nullptr;
	bool preset_renaming = false;
	CheckBox *preset_reset_check = nullptr; // Apply also clears effects the preset doesn't define.
	// Optional environment / DOF settings, and the selected light's or probe's extras.
	StudioScene3DEnvPanel *environment_panel = nullptr;
	StudioScene3DEnvPanel *item_panel = nullptr;
	StudioScene3DFoliagePanel *wind_panel = nullptr;
	StudioScene3DFoliagePanel *scatter_panel = nullptr;
	StudioScene3DTerrainPanel *terrain_panel = nullptr;
	bool preview_wind = true; // Editor only.
	void _set_preview_wind(bool p_on);
	void _apply_world_wind(); // Re-winds the built world without a rebuild.
	void _wind_changed();
	ConfirmationDialog *preset_confirm_dialog = nullptr; // Overwrite and Delete.
	bool preset_deleting = false;

	// Dialogs.
	ConfirmationDialog *new_dialog = nullptr;
	LineEdit *new_id_edit = nullptr;
	ConfirmationDialog *convert_dialog = nullptr;
	OptionButton *convert_option = nullptr;
	PackedStringArray convert_paths;
	ConfirmationDialog *discard_dialog = nullptr;
	EditorFileDialog *path_dialog = nullptr;
	StudioEventPicker *event_picker = nullptr;
	int event_field = -1; // The F_EVENT field the picker fills.
	int editing_field = -1; // The field being written, which _fill_fields() doesn't overwrite.
	ConfirmationDialog *prop_dialog = nullptr;
	LineEdit *prop_search = nullptr;
	ItemList *prop_list = nullptr;

	// Phase 2: the dropdown sources, re-read when a scene is opened or the view is shown.
	PackedStringArray switch_ids;
	PackedStringArray pool_ids;
	PackedStringArray mood_ids;
	// Phase 2: the buttons under a selected prop_3d, and inline parts.
	Control *prop_tools = nullptr;
	Button *edit_parts_button = nullptr;
	Button *save_reusable_button = nullptr;
	Button *open_maker_button = nullptr;
	StudioInlinePropDialog *inline_dialog = nullptr; // Made on first use.
	String inline_object_id; // The object it is editing.
	ConfirmationDialog *reusable_dialog = nullptr;
	LineEdit *reusable_id_edit = nullptr;
	Callable open_prop_callback;

	// Data helpers.
	Array _array(const String &p_key) const;
	Dictionary _camera() const;
	Dictionary _item(SelectionType p_type, int p_index) const;
	Dictionary _selected() const;
	int _selected_class() const;
	Dictionary _target_dict(Target p_target) const;
	void _set_dirty(bool p_dirty);
	void _set_status(const String &p_text);
	void _after_edit(bool p_rebuild_tree);
	void _after_lock_edit(); // Locks change nothing in the world, so no rebuild.
	void _push_snapshot(const Dictionary &p_scene);
	void _sync_start();
	AABB _object_bounds(const Dictionary &p_object) const;
	AABB _pick_bounds(const Dictionary &p_object) const;
	AABB _world_bounds(SelectionType p_type, int p_index) const;
	real_t _grid() const;
	real_t _angle_snap() const;
	String _unique_object_id() const;
	Vector3 _placement_point() const;
	Vector3 _ground_point_at(const Point2 &p_pos) const;
	Vector3 _take_placement();

	// Undo.
	void _push_undo(const String &p_key = String());
	void _undo();
	void _redo();
	void _restore(const Dictionary &p_scene);
	void _update_undo_buttons();

	// Files.
	void _refresh_scene_list();
	void _scene_list_selected(int p_index);
	// The area browser (studio_scene3d_tree.cpp): folders, Rename, Duplicate and Delete.
	void _select_loaded_area();
	PackedStringArray _area_paths(const PackedInt32Array &p_indices) const;
	void _area_menu_action(int p_id, const PackedInt32Array &p_indices);
	void _area_request(const PackedInt32Array &p_indices, int p_id);
	void _area_button_pressed(int p_id);
	bool _is_area_unsaved(const String &p_path) const;
	void _move_areas(const PackedInt32Array &p_indices, const String &p_folder);
	void _area_action_done(const String &p_old_path, const String &p_new_path, const String &p_status);
	// Hierarchy folders (studio_scene3d_tree.cpp).
	void _tree_item_collapsed(Object *p_item);
	Vector<Vector2i> _folderable_selection() const;
	Vector<Vector2i> _folder_contents(const String &p_folder_id) const;
	String _append_folder(const String &p_name);
	void _assign_folder(const Vector<Vector2i> &p_items, const String &p_folder_id);
	void _move_to_folder(const Vector<Vector2i> &p_items, const String &p_folder_id);
	void _new_folder();
	void _group_selection();
	void _ungroup();
	void _delete_folder(const String &p_folder_id);
	void _duplicate_folder(const String &p_folder_id);
	void _set_folder_locked(const String &p_folder_id, bool p_locked);
	void _frame_folder(const String &p_folder_id);
	void _rename_pressed();
	void _rename_confirmed();
	Variant _tree_get_drag_data(const Point2 &p_point);
	bool _tree_can_drop_data(const Point2 &p_point, const Variant &p_data) const;
	void _tree_drop_data(const Point2 &p_point, const Variant &p_data);
	void _apply_drop(const Array &p_items, const String &p_folder_id);
	// Tile stamping.
	void _stamp_toggled(bool p_pressed);
	void _lock_tiles_toggled(bool p_pressed);
	void _update_lock_tiles_button();
	// True when viewport clicks should skip this object (a tile while Lock Tiles applies).
	bool _viewport_skips(SelectionType p_type, int p_index) const;
	bool _stamp_input(const Ref<InputEvent> &p_event);
	bool _begin_stroke(const Point2 &p_pos, bool p_erase);
	void _stroke_to(const Point2 &p_pos);
	void _end_stroke();
	int _tile_under(const Point2 &p_pos, real_t &r_distance) const;
	void _apply_tile_pressed();
	void _floor_from_palette_pressed();
	void _open_file(const String &p_path);
	bool _save();
	void _save_pressed();
	void _new_pressed();
	void _new_confirmed();
	void _convert_pressed();
	void _convert_confirmed();
	void _discard_confirmed();
	void _close_scene();

	// World and selection.
	void _rebuild_world(const char *p_caller = __builtin_FUNCTION()); // p_caller labels the timing line.
	// Phase 6A.
	int walk_overlay_flags = 0; // StudioWalkCheck::OverlayFlags; off so Side Scroll stays uncluttered.
	ObjectID walk_overlay_world;
	MenuButton *walk_view_button = nullptr;
	void _refresh_walk_overlay();
	void _walk_view_toggled(int p_flag);
	bool _surface_point(const Point2 &p_pos, Vector3 &r_point) const;
	void _move_world_nodes(); // Re-places the selected items' nodes without a rebuild.
	Vector3 _weather_focus() const;
	void _update_selection_box();
	void _apply_camera_mode();
	void _set_camera_mode(bool p_camera_mode);
	void _track_camera_target(); // Follows the selection when it is the camera or a marker.
	Dictionary _active_camera() const; // The target marker, or the scene camera.
	void _apply_tree_click();
	void _update_aspect();
	void _rebuild_tree();
	void _sync_tree_selection();
	void _tree_multi_selected(Object *p_item, int p_column, bool p_selected);
	void _select(SelectionType p_type, int p_index);
	void _apply_pending_reveal();
	void _set_selection(const Vector<Vector2i> &p_items);
	void _toggle_selected(SelectionType p_type, int p_index);
	bool _is_selected(SelectionType p_type, int p_index) const;
	void _validate_selection();
	bool _pick(const Point2 &p_pos, SelectionType &r_type, int &r_index) const;
	void _box_select();
	void _draw_marquee();
	void _viewport_input(const Ref<InputEvent> &p_event);
	void _set_gizmo_mode(int p_mode);

	// Selection locking: objects and lights with "editor_locked" can't be changed, and viewport clicks go
	// through them. Editor only; the camera and its markers can't be locked.
	bool _is_locked(SelectionType p_type, int p_index) const;
	void _set_selection_locked(bool p_locked);
	void _unlock_all();
	void _popup_context_menu(const Vector2 &p_screen_position);
	void _tree_menu_requested(const Vector2 &p_position, int p_button);

	// Menus and tools.
	void _fill_add_items(PopupMenu *p_menu);
	void _context_menu_requested(const Vector2 &p_position);
	void _menu_id_pressed(int p_id);
	void _open_prop_picker();
	void _prop_picker_confirmed();
	void _add_object(const String &p_kind, const String &p_prop_id = String(), const String &p_name = String());
	void _add_light(const String &p_type);
	void _marker_from_view();
	void _camera_from_view();
	void _prop_list_activated(int p_index);
	void _refresh_props();
	void _duplicate_selected();
	void _copy_selected();
	void _paste();
	void _delete_selected();
	void _snap_to_floor();
	void _frame_selection();
	void _fold_toggled(bool p_pressed, int p_section);

	// Lighting presets. Applying one is an undoable scene edit; Save / Overwrite / Rename / Delete write
	// res://data/lighting_presets.json straight away.
	void _build_preset_bar();
	void _panel_changed();
	void _refresh_presets(const String &p_select_id = String());
	void _update_preset_buttons();
	String _selected_preset_id() const;
	void _preset_apply_pressed();
	void _preset_save_pressed();
	void _preset_rename_pressed();
	void _preset_overwrite_pressed();
	void _preset_delete_pressed();
	void _preset_name_confirmed();
	void _preset_confirm_confirmed();

	// Inspector.
	void _build_field(GridContainer *p_grid, int p_index);
	void _fill_fields();
	void _write_field(int p_index, const Variant &p_value, int p_axis);
	void _field_text(const String &p_text, int p_index);
	void _field_number(double p_value, int p_index, int p_axis);
	void _field_bool(bool p_pressed, int p_index);
	void _field_color(const Color &p_color, int p_index);
	void _field_option(int p_option, int p_index);
	void _field_browse(int p_index);
	// Milestone 3 QoL.
	void _field_pick_event(int p_index);
	void _event_picked(const String &p_event_id);
	void _center_camera_on_player();
	void _path_selected(const String &p_path);
	// Phase 2.
	void _load_choice_lists();
	void _fill_choice(int p_index, const String &p_current);
	void _field_choice(int p_option, int p_index);
	void _add_inline_prop();
	int _object_index(const String &p_object_id) const;
	void _update_prop_tools();
	void _edit_parts_pressed();
	void _inline_parts_applied(const Dictionary &p_prop);
	void _save_reusable_pressed();
	void _save_reusable_confirmed();
	void _open_maker_pressed();

protected:
	void _notification(int p_what);
	// Studio hotkeys (see STUDIO_SPEC.md, "Viewport keys"); quiet while flying or typing in a field.
	virtual void shortcut_input(const Ref<InputEvent> &p_event) override;
	// Tab (with its key repeats) is taken here, before the GUI can move focus with it.
	virtual void input(const Ref<InputEvent> &p_event) override;

	// StudioGizmo3D::Host.
	virtual StudioGizmo3D::State gizmo_get_state() const override;
	virtual void gizmo_set_state(const StudioGizmo3D::State &p_state) override;
	virtual void gizmo_drag_begin() override;
	virtual void gizmo_drag_end() override;

public:
	// Opens p_path (asking before discarding edits). Search and the Problem Checker use this.
	void open_scene(const String &p_path);
	// Problem Checker: opens p_path and selects the object (p_kind_key "object") or Camera Angle Marker
	// ("marker") whose ID is p_id. Waits for the discard question when there are unsaved edits.
	void reveal(const String &p_path, const String &p_kind_key, const String &p_id);
	// Milestone 3 Part 2: which folder this editor lists, saves and creates files in ("res://scenes" with
	// p_kind "scene", the default, or "res://maps" with "map": new maps are free-moving with a high
	// camera and a 1 m grid, and Convert 2D... is hidden).
	void set_area_folder(const String &p_folder, const String &p_kind);
	String get_area_folder() const { return area_folder; }
	bool has_unsaved_changes() const { return dirty; }
	bool has_unsaved_edits_to(const String &p_path) const { return dirty && !loaded_path.is_empty() && loaded_path == p_path; }
	bool save_if_dirty(String &r_summary);
	void set_dirty_callback(const Callable &p_callback) { dirty_callback = p_callback; }
	// Live reload (StudioAI). mode "safe" refuses over unsaved edits, "take_disk" moves them to the undo stack,
	// "keep_mine" keeps them and accepts the file on disk as seen.
	String get_loaded_path() const { return scene_open ? loaded_path : String(); }
	Dictionary reload_live(const String &p_mode, bool p_dry_run);
	void refresh_world(); // Rebuilds the view after props or textures changed on disk.
	void ai_test_edit(); // An unsaved edit, for the editor tests.
	void set_installment_id(const String &p_installment_id) { installment_id = p_installment_id; }
	// Called with (event_id, legacy dialogue_id) by the event picker's Open in Events (Side Scroll and Maps pass
	// their trigger Edit Event callback).
	void set_edit_event_callback(const Callable &p_callback);
	// Called with a res://props path by Edit in Prop Maker (Phase 2).
	void set_open_prop_callback(const Callable &p_callback) { open_prop_callback = p_callback; }
	// Reloads the 3D scene list (the page calls it when the 3D view is shown).
	void refresh();

	StudioScene3DEditor();
};
