
#pragma once

#include "core/templates/hash_map.h"

#include "core/math/aabb.h"
#include "core/math/basis.h"
#include "core/math/vector2.h"
#include "editor/plugins/studio_gizmo_3d.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/main/window.h"
#include "scene/resources/material.h"

class CheckBox;
class ColorPickerButton;
class ConfirmationDialog;
class EditorFileDialog;
class GridContainer;
class HFlowContainer;
class ImmediateMesh;
class Label;
class LineEdit;
class MenuButton;
class MeshInstance3D;
class Node3D;
class OptionButton;
class PopupMenu;
class StudioDragNumber;
class SpinBox;
class Sprite3D;
class StudioDockCanvas;
class StudioPropViewport;
class StudioSnapChoice;
class Tree;

// Studio > Assets: the 3D Prop Maker (Milestone 1, see STUDIO_SPEC.md, "3D props"). Parts (box, wedge,
// cylinder, sphere, cone, quad) are placed in a 3D viewport, moved, scaled and rotated with gizmos,
// given materials, and saved as res://props/<id>.json. The Node3D comes from StudioPropBuilder, the
// same builder the Database's Prop Library uses. The file importer that used to live here is now
// Database > Raw Assets (StudioRawAssetsPage).
class StudioAssetsPage : public VBoxContainer, public StudioGizmo3D::Host {
	GDCLASS(StudioAssetsPage, VBoxContainer);

	StudioDockCanvas *dock_canvas = nullptr;

	enum Group {
		GROUP_POSITION,
		GROUP_ROTATION,
		GROUP_SCALE,
	};

	// Right-click and "+ Add" menu item IDs. The Add IDs follow StudioPropBuilder::get_shapes().
	enum MenuId {
		MENU_ADD_BOX,
		MENU_ADD_WEDGE,
		MENU_ADD_CYLINDER,
		MENU_ADD_SPHERE,
		MENU_ADD_CONE,
		MENU_ADD_QUAD,
		MENU_ADD_FRAME,
		MENU_ADD_TUBE,
		MENU_ADD_ELBOW,
		MENU_ADD_ARCH,
		MENU_ADD_STAIRS,
		MENU_ADD_RAILING,
		MENU_ADD_PATH,
		MENU_MIRROR_X,
		MENU_MIRROR_Y,
		MENU_MIRROR_Z,
		MENU_FOCUS,
		MENU_SNAP,
		MENU_DUPLICATE,
		MENU_COPY,
		MENU_PASTE,
		MENU_DELETE,
		MENU_ADD_OMNI,
		MENU_ADD_SPOT,
		MENU_LOCK,
		MENU_UNLOCK,
		MENU_UNLOCK_ALL,
	};

	// Click tools: while one is on, a left click on a part's face uses it instead of selecting.
	enum Tool {
		TOOL_NONE,
		TOOL_SURFACE, // Surface Snap.
		TOOL_SCATTER,
		TOOL_EYEDROPPER,
		TOOL_BUCKET,
	};

	// Data. prop is a normalized StudioPropBuilder dictionary; undo snapshots are deep copies of it.
	Dictionary prop;
	String loaded_path; // The file prop came from, "" for a new prop.
	bool dirty = false;
	Callable dirty_callback;
	// The selection: part indices. selected is the primary part (the last one picked), which the gizmo
	// sits on and the inspector edits.
	Vector<int> selection;
	int selected = -1;
	bool updating = false;
	bool updating_tree = false;
	Vector<Dictionary> undo_stack;
	Vector<Dictionary> redo_stack;
	String last_undo_key;
	uint64_t last_undo_ticks = 0;
	String pending_open_path; // Waiting on the discard confirmation.
	bool pending_new = false;
	// Phase 2, inline edit mode (edit_inline()): the parts belong to a 3D object, so Apply / Cancel replace
	// New / Save and there is no ID.
	bool inline_mode = false;
	bool pending_cancel = false;
	Callable apply_callback;
	Callable cancel_callback;
	Button *new_button = nullptr;
	Button *save_button = nullptr;
	Button *apply_button = nullptr;
	Button *cancel_button = nullptr;
	Label *id_label = nullptr;

	// Viewport interaction: the shared gizmo.
	StudioGizmo3D gizmo;
	// Group gizmo drags: the selection as it was when the drag began (parallel to selection).
	Vector<Dictionary> group_start_parts;
	StudioGizmo3D::State group_start_state;

	// Box select.
	bool marquee_pending = false;
	bool marquee_active = false;
	bool marquee_additive = false;
	Point2 marquee_from;
	Point2 marquee_to;
	Control *marquee_overlay = nullptr;

	// Where the next added part goes (the right-clicked surface point), else the prop origin.
	bool has_place_point = false;
	Vector3 place_point;

	// Toolbar.
	MenuButton *add_menu_button = nullptr;
	Button *mode_buttons[5] = {}; // By StudioGizmo3D::Mode: Move, Scale, Rotate, Select, Face.
	Array part_clipboard; // Copied parts.
	StudioSnapChoice *grid_snap = nullptr;
	StudioSnapChoice *rotation_snap = nullptr;
	OptionButton *pivot_option = nullptr;
	Button *undo_button = nullptr;
	Button *redo_button = nullptr;
	Label *status_label = nullptr;

	// Viewport and its overlays.
	StudioPropViewport *viewport = nullptr;
	MeshInstance3D *selection_box = nullptr;
	MeshInstance3D *pivot_marker = nullptr;
	PopupMenu *context_menu = nullptr;

	// Inspector: the prop.
	LineEdit *name_edit = nullptr;
	LineEdit *id_edit = nullptr;
	LineEdit *tags_edit = nullptr;
	CheckBox *collision_check = nullptr;
	StudioDragNumber *prop_opacity_spin = nullptr;
	// Physics defaults (see STUDIO_SPEC.md, "Physics props"): the mode, then mass, friction, bounce,
	// gravity_scale and push_impulse. A value at its default isn't stored.
	OptionButton *physics_mode_option = nullptr;
	StudioDragNumber *physics_spins[5] = {};
	StudioDragNumber *part_opacity_spin = nullptr;
	Tree *parts_tree = nullptr;

	// Inspector: the selected part.
	Control *part_box = nullptr;
	LineEdit *part_name_edit = nullptr;
	Label *shape_label = nullptr;
	// The selected part's "shape_params" rows (studio_assets_page_shapes.cpp), rebuilt when the shape changes.
	GridContainer *shape_grid = nullptr;
	Control *shape_frame = nullptr;
	String shape_fields_for;
	HashMap<String, Control *> shape_controls;
	// Path point editing (studio_assets_page_path.cpp). The handle: 0 the point, 1 its "in", 2 its "out".
	bool path_edit = false;
	int path_point = -1;
	int path_handle = 0;
	SpinBox *path_size_spins[2] = {};
	LineEdit *path_outline = nullptr;
	Button *path_edit_button = nullptr;
	Button *path_buttons[4] = {};
	StudioDragNumber *vec_spins[3][3] = {};
	LineEdit *texture_edit = nullptr;
	LineEdit *normal_edit = nullptr; // Triplanar normal map (texture_dialog_face -2).
	StudioDragNumber *normal_scale_spin = nullptr;
	LineEdit *roughness_map_edit = nullptr; // Triplanar roughness map (texture_dialog_face -3).
	CheckBox *triplanar_check = nullptr;
	ColorPickerButton *tint_picker = nullptr;
	StudioDragNumber *uv_spin = nullptr;
	StudioDragNumber *roughness_spin = nullptr;
	ColorPickerButton *emission_picker = nullptr;
	StudioDragNumber *emission_energy_spin = nullptr;
	OptionButton *filter_option = nullptr;
	Control *faces_box = nullptr;
	struct FaceRow {
		String face;
		Control *row = nullptr;
		LineEdit *edit = nullptr;
		OptionButton *preset = nullptr; // face_presets[face].
	};
	Vector<FaceRow> face_rows;

	// Material presets and the extra channels (studio_assets_page_materials.cpp).
	LineEdit *extra_map_edits[3] = {}; // Metallic, AO, emission (texture_dialog_face -4, -5, -6).
	SpinBox *ao_affect_spin = nullptr;
	SpinBox *cutoff_spin = nullptr;
	SpinBox *sharpness_spin = nullptr;
	OptionButton *transparency_option = nullptr;
	OptionButton *cull_option = nullptr;
	Label *override_label = nullptr;
	MenuButton *reset_override_button = nullptr;
	Button *detach_button = nullptr;
	Button *update_preset_button = nullptr;
	ConfirmationDialog *save_preset_dialog = nullptr;
	LineEdit *save_preset_name = nullptr;
	ConfirmationDialog *update_preset_dialog = nullptr;
	uint64_t preset_list_generation = UINT64_MAX; // The prop cache generation the lists were filled at.

	String _map_key_for_code(int p_code) const;
	void _build_preset_controls(GridContainer *p_grid);
	void _update_preset_buttons();
	void _refresh_material_presets(bool p_force);
	void _fill_preset_fields(const Dictionary &p_stored, const Dictionary &p_effective);
	template <typename F>
	void _edit_selected_materials(F p_apply); // Only used in that file.
	void _face_preset_selected(int p_index, int p_row);
	void _reset_override_pressed(int p_index);
	void _detach_preset_pressed();
	void _save_preset_pressed();
	void _save_preset_confirmed();
	void _update_preset_pressed();
	void _update_preset_confirmed();
	void _extra_map_text_changed(const String &p_text, int p_code);
	void _extra_number_changed(double p_value, const String &p_key);
	void _transparency_selected(int p_index);
	void _cull_selected(int p_index);

	EditorFileDialog *texture_dialog = nullptr;
	int texture_dialog_face = -1; // -1: the part's texture; otherwise an index into face_rows.
	ConfirmationDialog *discard_dialog = nullptr;

	// Embedded lights: one at a time, and never together with a part selection.
	int selected_light = -1;
	Tree *lights_tree = nullptr;
	Control *light_box = nullptr;
	LineEdit *light_name_edit = nullptr;
	OptionButton *light_type_option = nullptr;
	StudioDragNumber *light_spins[2][3] = {}; // Position, rotation.
	ColorPickerButton *light_color_picker = nullptr;
	StudioDragNumber *light_energy_spin = nullptr;
	StudioDragNumber *light_range_spin = nullptr;
	StudioDragNumber *light_angle_spin = nullptr;
	StudioDragNumber *light_opacity_spin = nullptr;
	CheckBox *light_ray_check = nullptr;
	CheckBox *light_shadow_check = nullptr;
	StudioDragNumber *light_shadow_blur_spin = nullptr;
	MeshInstance3D *light_overlay = nullptr;

	// Viewport tools.
	Tool tool = TOOL_NONE;
	Button *tool_buttons[5] = {}; // By Tool; TOOL_NONE has none.
	OptionButton *surface_shape_option = nullptr;
	OptionButton *symmetry_option = nullptr; // Off, Mirror X, Mirror Z.
	OptionButton *pivot_snap_option = nullptr; // 0: the part's centre.
	Vector<int> group_twins; // Parallel to selection during a gizmo drag: the mirror twin of each, or -1.
	Dictionary material_clipboard; // The eyedropper's material.
	Array scatter_sources;
	bool scatter_stroke = false;
	Vector3 scatter_last;
	real_t scatter_spacing = 0.5;
	int scatter_limit = 0; // Parts that existed when the stroke began; copies don't stack on each other.

	// Character Reference: a viewport overlay only, never part of the prop.
	OptionButton *character_option = nullptr;
	OptionButton *sheet_option = nullptr;
	OptionButton *facing_option = nullptr;
	StudioDragNumber *reference_pixel_spin = nullptr; // Metres per sheet pixel, as on a scene NPC.
	Sprite3D *reference_sprite = nullptr;
	String reference_id;
	Vector3 reference_position = Vector3(1.0, 0.0, 0.0);
	bool reference_dragging = false;
	Vector3 reference_grab; // The feet minus the point the drag started on.
	double reference_time = 0.0;

	// Material and parametric tools.
	OptionButton *preset_option = nullptr;
	StudioDragNumber *metallic_spin = nullptr;
	StudioDragNumber *alpha_spin = nullptr;
	StudioDragNumber *uv_offset_spins[3] = {};
	Button *punch_button = nullptr;
	Button *hollow_button = nullptr;
	Button *flush_button = nullptr;
	ConfirmationDialog *punch_dialog = nullptr;
	OptionButton *punch_type_option = nullptr;
	OptionButton *punch_axis_option = nullptr;
	StudioDragNumber *punch_spins[4] = {}; // Width, height, horizontal offset, vertical offset.
	ConfirmationDialog *hollow_dialog = nullptr;
	StudioDragNumber *hollow_spin = nullptr;
	CheckBox *hollow_floor_check = nullptr;
	CheckBox *hollow_ceiling_check = nullptr;

	// Locking.
	bool _is_part_locked(int p_index) const;
	bool _is_light_locked(int p_index) const;
	Vector<int> _unlocked_selection() const;
	void _set_selection_locked(bool p_locked);
	void _unlock_all();
	void _update_lock_state();
	void _popup_context_menu(const Vector2 &p_screen_position);
	void _tree_menu_requested(const Vector2 &p_position, int p_button, bool p_lights);

	// Symmetry.
	int _symmetry_axis() const; // -1: off.
	Vector<int> _find_twins(const Vector<int> &p_parts) const;
	void _sync_twins(const Vector<int> &p_parts, const Vector<int> &p_twins, bool p_geometry, bool p_material);
	void _spawn_twins(const Vector<int> &p_parts);

	// Lights.
	Array _lights() const;
	Dictionary _light(int p_index) const;
	bool _has_light() const;
	void _add_light(const String &p_type);
	void _select_light(int p_index);
	void _delete_light();
	void _duplicate_light();
	void _rebuild_light_tree();
	void _light_tree_selected();
	void _fill_light_fields();
	void _set_light_value(const String &p_key, const Variant &p_value, const String &p_undo_key);
	void _light_name_changed(const String &p_text);
	void _light_type_selected(int p_index);
	void _light_vec_changed(double p_value, int p_group, int p_axis);
	void _light_color_changed(const Color &p_color);
	void _light_number_changed(double p_value, const String &p_key);
	void _light_flag_toggled(bool p_pressed, const String &p_key);
	int _pick_light(const Point2 &p_pos, real_t &r_distance) const;
	void _update_light_overlay();

	// Character Reference.
	void _refresh_characters();
	void _character_selected(int p_index);
	void _reference_option_selected(int p_index);
	void _reference_scale_changed(double p_value);
	void _reset_reference();
	void _update_reference();
	bool _reference_hit(const Point2 &p_pos, real_t &r_distance) const;
	void _drag_reference(const Ref<InputEventMouseMotion> &p_motion);
	void _night_toggled(bool p_pressed);

	// Click tools.
	void _set_tool(int p_tool);
	void _tool_toggled(bool p_pressed, int p_tool);
	int _raycast(const Point2 &p_pos, bool p_include_locked, int p_limit, Vector3 &r_point, Vector3 &r_normal, real_t &r_distance) const;
	bool _tool_press(const Ref<InputEventMouseButton> &p_button);
	void _surface_click(const Vector3 &p_point, const Vector3 &p_normal, bool p_move_selection);
	void _scatter_stamp(const Vector3 &p_point, const Vector3 &p_normal);
	void _paint_part(int p_index);
	Vector3 _pivot_world() const; // The primary part's rotation pivot.
	bool _has_pivot_snap() const;
	void _pivot_snap_selected(int p_index);

	// Materials and parametric tools.
	void _preset_selected(int p_index);
	void _metallic_changed(double p_value);
	void _alpha_changed(double p_value);
	void _uv_offset_changed(double p_value, int p_axis);
	void _punch_pressed();
	void _punch_confirmed();
	void _hollow_pressed();
	void _hollow_confirmed();
	void _flush_pressed();
	void _replace_with_pieces(const Array &p_pieces);

	// Construction of the newer UI.
	void _build_tool_row();
	void _build_light_inspector(Control *p_inspector);
	void _build_material_extras(GridContainer *p_grid);
	void _build_parametric_tools(Control *p_content);

	// Data helpers.
	Array _parts() const;
	Dictionary _part(int p_index) const;
	bool _has_selection() const;
	String _unique_part_name(const String &p_base) const;
	real_t _grid_snap() const;
	real_t _rotation_snap() const;
	void _set_dirty(bool p_dirty);
	void _set_status(const String &p_text);

	// Undo and redo.
	void _push_undo(const String &p_key = String());
	void _undo();
	void _redo();
	void _restore(const Dictionary &p_prop);
	void _update_undo_buttons();

	// Loading and saving.
	void _new_prop();
	bool _load_prop(const String &p_path);
	bool _save();
	void _save_pressed();
	void _discard_confirmed();
	void _new_pressed();
	void _refresh_all();
	void _apply_pressed();

	// Part operations.
	void _add_part(const String &p_shape);
	void _append_copies(const Array &p_sources, const String &p_suffix, const Vector3 &p_offset);
	Array _selected_parts() const;
	void _duplicate_selected();
	void _mirror_selected(int p_axis);
	void _delete_selected();
	void _copy_selected();
	void _paste();
	void _snap_to_floor();
	void _part_edited(const String &p_undo_key);

	// Selection.
	void _select(int p_index);
	void _set_selection(const Vector<int> &p_parts);
	void _toggle_selected(int p_index);
	bool _is_selected(int p_index) const;
	void _validate_selection();
	void _sync_tree_selection();
	void _tree_multi_selected(Object *p_item, int p_column, bool p_selected);
	AABB _part_world_aabb(int p_index) const;
	void _box_select();
	void _draw_marquee();

	// Menus.
	void _fill_add_items(PopupMenu *p_menu);
	void _clear_place_point();
	void _context_menu_requested(const Vector2 &p_position);
	void _menu_id_pressed(int p_id);

	// Preview, overlays and gizmos.
	void _rebuild_preview();
	void _update_overlays();
	void _set_mode(int p_mode);
	int _pick_part(const Point2 &p_pos) const;
	Vector3 _surface_point_at(const Point2 &p_pos) const;
	void _frame_selection();
	void _viewport_input(const Ref<InputEvent> &p_event);

	// Inspector.
	void _rebuild_tree();
	void _fill_part_fields();
	void _build_shape_fields(Control *p_parent);
	void _fill_shape_fields(const Dictionary &p_part);
	void _shape_number_changed(double p_value, const String &p_key);
	void _shape_toggled(bool p_pressed, const String &p_key);
	void _shape_option_selected(int p_index, const String &p_key);
	void _set_shape_param(const String &p_key, const Variant &p_value);
	bool _path_active() const;
	Vector3 _path_marker(const Dictionary &p_part, const Dictionary &p_point, int p_handle) const;
	bool _path_gizmo_state(StudioGizmo3D::State &r_state) const;
	void _path_apply(const Array &p_points);
	bool _path_drag(const Vector3 &p_position);
	bool _path_press(const Point2 &p_pos);
	void _path_overlay(const Ref<ImmediateMesh> &p_lines);
	bool _path_delete_point();
	void _path_edit_toggled(bool p_on);
	void _path_insert_pressed();
	void _path_delete_pressed();
	void _path_handles_pressed(bool p_smooth);
	void _path_profile_size_changed(double p_value, int p_axis);
	void _path_outline_submitted(const String &p_text);
	void _path_outline_left();
	void _build_path_fields();
	void _fill_path_fields(const Dictionary &p_part);
	void _name_changed(const String &p_text);
	void _id_changed(const String &p_text);
	void _tags_changed(const String &p_text);
	void _collision_toggled(bool p_pressed);
	void _prop_opacity_changed(double p_value);
	void _physics_mode_selected(int p_index);
	void _physics_value_changed(double p_value, int p_field);
	void _store_physics_value(const String &p_key, const Variant &p_value);
	void _fill_physics_fields();
	void _part_opacity_changed(double p_value);
	void _pivot_selected(int p_index);
	void _part_name_changed(const String &p_text);
	void _vec_changed(double p_value, int p_group, int p_axis);
	void _texture_text_changed(const String &p_text);
	void _triplanar_toggled(bool p_pressed);
	void _tint_changed(const Color &p_color);
	void _uv_changed(double p_value);
	void _roughness_changed(double p_value);
	void _emission_color_changed(const Color &p_color);
	void _emission_energy_changed(double p_value);
	void _filter_selected(int p_index);
	void _face_text_changed(const String &p_text, int p_row);
	void _texture_browse(int p_face);
	void _texture_clear(int p_face);
	void _normal_text_changed(const String &p_text);
	void _normal_scale_changed(double p_value);
	void _roughness_map_text_changed(const String &p_text);	void _texture_selected(const String &p_path);
	void _set_material_value(const String &p_key, const Variant &p_value, const String &p_undo_key);

protected:
	void _notification(int p_what);
	// Studio hotkeys (see STUDIO_SPEC.md, "Viewport keys"): Select V / Esc, Move M, Scale E, Rotate R,
	// Face Resize T, F, End, Ctrl+D / C / V / Z / Y, Ctrl+L / Ctrl+Shift+L (lock / unlock),
	// Delete / Backspace. Quiet while flying or typing in a field.
	virtual void shortcut_input(const Ref<InputEvent> &p_event) override;

	// StudioGizmo3D::Host.
	virtual StudioGizmo3D::State gizmo_get_state() const override;
	virtual void gizmo_set_state(const StudioGizmo3D::State &p_state) override;
	virtual void gizmo_drag_begin() override;

public:
	// Opens the prop file p_path in the Maker (an empty path starts a new prop), asking before
	// discarding unsaved edits.
	void request_open(const String &p_path);

	// Edits p_prop ({name, pivot_preset, has_collision, parts}) without a file. Apply calls p_on_apply with
	// the edited Dictionary; Cancel (asking first when there are edits) calls p_on_cancel.
	void edit_inline(const Dictionary &p_prop, const Callable &p_on_apply, const Callable &p_on_cancel);
	void request_cancel();

	// Studio > Save All (Ctrl+S), and the Assets tab's " *" marker.
	bool save_if_dirty(String &r_summary);
	bool has_unsaved_changes() const { return dirty; }
	void set_dirty_callback(const Callable &p_callback) { dirty_callback = p_callback; }

	StudioAssetsPage();
};

// The Prop Maker in a window, editing a 3D object's inline parts (Phase 2, "Edit Parts...").
class StudioInlinePropDialog : public Window {
	GDCLASS(StudioInlinePropDialog, Window);

	StudioAssetsPage *page = nullptr;
	Callable done_callback;

	void _applied(const Dictionary &p_prop);
	void _cancelled();
	void _close_pressed();

public:
	// p_on_apply gets the edited Dictionary; nothing is called on Cancel.
	void edit(const Dictionary &p_prop, const Callable &p_on_apply);

	StudioInlinePropDialog();
};
