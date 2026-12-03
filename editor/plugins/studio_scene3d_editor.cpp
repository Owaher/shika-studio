#include "studio_scene3d_editor.h"

#include "core/config/project_settings.h"
#include "core/input/input_event.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/math/math_funcs.h"
#include "core/math/plane.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "core/templates/hash_map.h"
#include "editor/plugins/studio_event_picker.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/plugins/studio_assets_page.h" // StudioInlinePropDialog.
#include "editor/plugins/studio_database_page.h"
#include "editor/plugins/studio_npc_generator.h" // StudioNpc::list_pools().
#include "editor/plugins/studio_editor_plugin.h" // StudioUI, StudioAreas.
#include "editor/plugins/studio_prop_builder.h"
#include "editor/plugins/studio_prop_viewport.h"
#include "editor/plugins/studio_scene3d_builder.h"
#include "editor/themes/editor_scale.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/gui/aspect_ratio_container.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/color_picker.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/option_button.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/separator.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/split_container.h"
#include "scene/gui/tree.h"
#include "scene/resources/immediate_mesh.h"
#include "scene/resources/material.h"
#include "scene/scene_string_names.h"

using namespace StudioScene3D;

static constexpr double GRID_SNAP_VALUES[] = { 0.05, 0.1, 0.25, 0.5, 1.0 }; // 1 m is the 3D map default.
static constexpr int GRID_SNAP_COUNT = sizeof(GRID_SNAP_VALUES) / sizeof(GRID_SNAP_VALUES[0]);
static constexpr double ANGLE_SNAP_VALUES[] = { 15.0, 45.0 };
static constexpr int UNDO_LIMIT_3D = 50;
static constexpr uint64_t UNDO_COALESCE_MSEC_3D = 800;

// Item classes, for the inspector's per-field masks.
enum ItemClass {
	CLS_PROP,
	CLS_SPRITE,
	CLS_NPC,
	CLS_SPAWN,
	CLS_TRIGGER,
	CLS_LIGHT_DIR,
	CLS_LIGHT_OMNI,
	CLS_LIGHT_SPOT,
	CLS_MARKER,
	CLS_CAMERA,
	CLS_CROWD, // Phase 2.
};
#define CLS_BIT(c) (1 << (c))
static constexpr int MASK_SPRITES = CLS_BIT(CLS_SPRITE) | CLS_BIT(CLS_NPC) | CLS_BIT(CLS_SPAWN);
static constexpr int MASK_OBJECTS = CLS_BIT(CLS_PROP) | MASK_SPRITES | CLS_BIT(CLS_TRIGGER) | CLS_BIT(CLS_CROWD);
static constexpr int MASK_CONDITION = CLS_BIT(CLS_NPC) | CLS_BIT(CLS_TRIGGER);
static constexpr int MASK_LIGHTS = CLS_BIT(CLS_LIGHT_DIR) | CLS_BIT(CLS_LIGHT_OMNI) | CLS_BIT(CLS_LIGHT_SPOT);
static constexpr int MASK_NAMED = MASK_OBJECTS | MASK_LIGHTS | CLS_BIT(CLS_MARKER);
static constexpr int MASK_TRANSFORM = MASK_NAMED | CLS_BIT(CLS_CAMERA);

// The inspector, one row per field. Scene, environment and fog fields always show; item fields show for
// the item classes in their mask. Target: 0 scene, 1 environment, 2 fog, 3 selected item. Type: 0 text,
// 1 number, 2 integer, 3 check, 4 color, 5 option ("value:Label,..."), 6 vector, 7 file path ("video" in
// the options for .ogv), 8 event, 9 project dropdown ("switch", "pool" or "mood").
struct StudioScene3DFieldRow {
	int target;
	const char *key;
	const char *label;
	int type;
	double min;
	double max;
	double step;
	const char *options;
	int classes;
};

static const StudioScene3DFieldRow FIELD_ROWS[] = {
	{ 0, "title", TTRC("Title"), 0, 0, 0, 0, "", 0 },
	{ 0, "chapter", TTRC("Chapter"), 2, 1, 99, 1, "", 0 },
	{ 0, "music", TTRC("Music"), 0, 0, 0, 0, "", 0 },
	{ 0, "movement", TTRC("Movement"), 5, 0, 0, 0, "side:Side (X),free:Free (X/Z)", 0 },
	{ 0, "sprite_sheet", TTRC("Sprite Sheet"), 5, 0, 0, 0, "auto:Auto,side:Side Scroll Sheet,rpg:RPG Sheet", 0 },
	{ 0, "walk_speed", TTRC("Walk Speed (m/s)"), 1, 0.1, 50, 0.1, "", 0 },
	{ 0, "floor_height", TTRC("Floor Height (m)"), 1, -1000, 1000, 0.05, "", 0 },
	{ 0, "weather_preset", TTRC("Weather"), 5, 0, 0, 0, "none:None,snow:Snow,rain:Rain,dust_motes:Dust Motes,leaves:Leaves,embers:Embers,ash:Ash,fireflies:Fireflies,wind_streaks:Wind Streaks", 0 },
	{ 0, "weather_intensity", TTRC("Weather Intensity"), 1, 0, 3, 0.05, "", 0 },
	{ 0, "camera_follow_player", TTRC("Camera Follows Player"), 3, 0, 0, 0, "", 0 },
	{ 0, "use_bounds", TTRC("Walk Bounds"), 3, 0, 0, 0, "", 0 },
	{ 0, "bounds_min", TTRC("Bounds Min"), 6, -10000, 10000, 0.1, "", 0 },
	{ 0, "bounds_max", TTRC("Bounds Max"), 6, -10000, 10000, 0.1, "", 0 },
	{ 0, "mood_preset", TTRC("Mood Preset"), 9, 0, 0, 0, "mood", 0 },
	{ 0, "atmo_blur", TTRC("Atmosphere Blur"), 1, 0, 1, 0.01, "", 0 },
	{ 0, "atmo_heat", TTRC("Heat Shimmer"), 1, 0, 1, 0.01, "", 0 },
	{ 0, "atmo_grain", TTRC("Film Grain"), 1, 0, 1, 0.01, "", 0 },
	{ 1, "background_color", TTRC("Background"), 4, 0, 0, 0, "", 0 },
	{ 1, "ambient_color", TTRC("Ambient Color"), 4, 0, 0, 0, "", 0 },
	{ 1, "ambient_energy", TTRC("Ambient Energy"), 1, 0, 8, 0.05, "", 0 },
	{ 2, "enabled", TTRC("Fog"), 3, 0, 0, 0, "", 0 },
	{ 2, "mode", TTRC("Fog Mode"), 5, 0, 0, 0, "exponential:Exponential,linear:Linear", 0 },
	{ 2, "color", TTRC("Fog Color"), 4, 0, 0, 0, "", 0 },
	{ 2, "density", TTRC("Fog Density"), 1, 0, 1, 0.001, "", 0 },
	{ 2, "start", TTRC("Fog Start"), 1, 0, 500, 0.5, "", 0 },
	{ 2, "end", TTRC("Fog End"), 1, 0, 1000, 0.5, "", 0 },
	{ 3, "name", TTRC("Name"), 0, 0, 0, 0, "", MASK_NAMED },
	{ 3, "id", TTRC("ID"), 0, 0, 0, 0, "", CLS_BIT(CLS_MARKER) | MASK_LIGHTS },
	{ 3, "prop_id", TTRC("Prop ID"), 0, 0, 0, 0, "", CLS_BIT(CLS_PROP) },
	{ 3, "texture_path", TTRC("Texture"), 7, 0, 0, 0, "", MASK_SPRITES },
	{ 3, "display_name", TTRC("Display Name"), 0, 0, 0, 0, "", MASK_CONDITION },
	{ 3, "character_id", TTRC("Character ID"), 0, 0, 0, 0, "", CLS_BIT(CLS_NPC) | CLS_BIT(CLS_SPAWN) },
	{ 3, "facing", TTRC("Facing"), 5, 0, 0, 0, "down:Down,up:Up,left:Left,right:Right", CLS_BIT(CLS_NPC) },
	{ 3, "passable", TTRC("Passable"), 3, 0, 0, 0, "", CLS_BIT(CLS_NPC) },
	{ 3, "pool", TTRC("NPC Pool"), 9, 0, 0, 0, "pool", CLS_BIT(CLS_CROWD) },
	{ 3, "density", TTRC("Density"), 2, 0, 20, 1, "", CLS_BIT(CLS_CROWD) },
	{ 3, "behavior", TTRC("Behavior"), 5, 0, 0, 0, "pass_through:Pass Through,stroll_pause:Stroll & Pause", CLS_BIT(CLS_CROWD) },
	{ 3, "interact_radius", TTRC("Interact Radius (m)"), 1, 0.1, 20, 0.1, "", CLS_BIT(CLS_NPC) },
	{ 3, "billboard_mode", TTRC("Billboard"), 5, 0, 0, 0, "disabled:Disabled,fixed_y:Fixed Y,enabled:Billboard", MASK_SPRITES },
	{ 3, "filter_nearest", TTRC("Nearest Filter"), 3, 0, 0, 0, "", MASK_SPRITES },
	{ 3, "pixel_size", TTRC("Pixel Size (m)"), 1, 0.001, 1, 0.001, "", MASK_SPRITES },
	{ 3, "trigger_type", TTRC("Trigger Type"), 5, 0, 0, 0, "event:Event,exit:Exit,area:Area", CLS_BIT(CLS_TRIGGER) },
	{ 3, "activation", TTRC("Activation"), 5, 0, 0, 0, "touch:Touch,action:Action Key,autorun:Autorun (On Enter)", CLS_BIT(CLS_TRIGGER) },
	{ 3, "once", TTRC("Once"), 3, 0, 0, 0, "", CLS_BIT(CLS_TRIGGER) | CLS_BIT(CLS_NPC) },
	{ 3, "event_id", TTRC("Event"), 8, 0, 0, 0, "", CLS_BIT(CLS_TRIGGER) | CLS_BIT(CLS_NPC) },
	{ 3, "target_scene", TTRC("Target Scene"), 0, 0, 0, 0, "", CLS_BIT(CLS_TRIGGER) },
	{ 3, "door_id", TTRC("Door ID"), 0, 0, 0, 0, "", CLS_BIT(CLS_TRIGGER) },
	{ 3, "target_door", TTRC("Target Door"), 0, 0, 0, 0, "", CLS_BIT(CLS_TRIGGER) },
	{ 3, "target_position", TTRC("Target Position"), 6, -1000, 1000, 0.01, "", CLS_BIT(CLS_TRIGGER) },
	{ 3, "attach_to", TTRC("Attach To (object ID)"), 0, 0, 0, 0, "", CLS_BIT(CLS_TRIGGER) },
	{ 3, "locked", TTRC("Locked (exits)"), 3, 0, 0, 0, "", CLS_BIT(CLS_TRIGGER) },
	{ 3, "locked_message", TTRC("Locked Message"), 0, 0, 0, 0, "", CLS_BIT(CLS_TRIGGER) },
	{ 3, "transition_video", TTRC("Transition Video"), 7, 0, 0, 0, "video", CLS_BIT(CLS_TRIGGER) },
	{ 3, "condition_switch", TTRC("Only When Switch"), 9, 0, 0, 0, "switch", MASK_CONDITION },
	{ 3, "condition_state", TTRC("Switch Is"), 5, 0, 0, 0, "on:On,off:Off", MASK_CONDITION },
	{ 3, "position", TTRC("Position"), 6, -1000, 1000, 0.01, "", MASK_TRANSFORM },
	{ 3, "rotation_deg", TTRC("Rotation"), 6, -360, 360, 0.1, "", MASK_TRANSFORM },
	{ 3, "scale", TTRC("Scale"), 6, 0.01, 100, 0.01, "", CLS_BIT(CLS_PROP) | MASK_SPRITES },
	{ 3, "size", TTRC("Size (m)"), 6, 0.05, 500, 0.01, "", CLS_BIT(CLS_TRIGGER) | CLS_BIT(CLS_CROWD) },
	{ 3, "color", TTRC("Light Color"), 4, 0, 0, 0, "", MASK_LIGHTS },
	{ 3, "energy", TTRC("Energy"), 1, 0, 16, 0.05, "", MASK_LIGHTS },
	{ 3, "range", TTRC("Range"), 1, 0.1, 200, 0.1, "", CLS_BIT(CLS_LIGHT_OMNI) | CLS_BIT(CLS_LIGHT_SPOT) },
	{ 3, "spot_angle", TTRC("Spot Angle"), 1, 1, 89, 0.5, "", CLS_BIT(CLS_LIGHT_SPOT) },
	{ 3, "shadow_enabled", TTRC("Shadows"), 3, 0, 0, 0, "", MASK_LIGHTS },
	{ 3, "god_ray", TTRC("God Ray"), 3, 0, 0, 0, "", CLS_BIT(CLS_LIGHT_SPOT) },
	{ 3, "ray_opacity", TTRC("Ray Opacity"), 1, 0, 1, 0.01, "", CLS_BIT(CLS_LIGHT_SPOT) },
};

static constexpr int FIELD_COUNT = sizeof(FIELD_ROWS) / sizeof(FIELD_ROWS[0]);

static Ref<StandardMaterial3D> _selection_material() {
	Ref<StandardMaterial3D> mat;
	mat.instantiate();
	mat->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	mat->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	mat->set_flag(BaseMaterial3D::FLAG_DISABLE_DEPTH_TEST, true);
	mat->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	mat->set_render_priority(100);
	return mat;
}

// ---------------------------------------------------------------------------------------------
// Data helpers.

Array StudioScene3DEditor::_array(const String &p_key) const {
	return scene.get(p_key, Array());
}

Dictionary StudioScene3DEditor::_camera() const {
	return scene.get("camera", Dictionary());
}

Dictionary StudioScene3DEditor::_item(SelectionType p_type, int p_index) const {
	Array list;
	switch (p_type) {
		case SEL_OBJECT:
			list = _array("objects");
			break;
		case SEL_LIGHT:
			list = _array("lights");
			break;
		case SEL_MARKER:
			list = _camera().get("markers", Array());
			break;
		case SEL_CAMERA:
			return _camera();
		default:
			return Dictionary();
	}
	return p_index >= 0 && p_index < list.size() ? Dictionary(list[p_index]) : Dictionary();
}

Dictionary StudioScene3DEditor::_selected() const {
	return scene_open ? _item(sel_type, sel_index) : Dictionary();
}

int StudioScene3DEditor::_selected_class() const {
	const Dictionary item = _selected();
	if (item.is_empty()) {
		return -1;
	}
	if (sel_type == SEL_CAMERA) {
		return CLS_CAMERA;
	}
	if (sel_type == SEL_MARKER) {
		return CLS_MARKER;
	}
	if (sel_type == SEL_LIGHT) {
		const String type = String(item.get("type", "omni"));
		return type == "directional" ? CLS_LIGHT_DIR : (type == "spot" ? CLS_LIGHT_SPOT : CLS_LIGHT_OMNI);
	}
	const String kind = String(item.get("kind", "prop_3d"));
	if (kind == "sprite_2d") {
		return CLS_SPRITE;
	}
	if (kind == "npc") {
		return CLS_NPC;
	}
	if (kind == "player_spawn") {
		return CLS_SPAWN;
	}
	if (kind == "crowd_zone_3d") {
		return CLS_CROWD;
	}
	return kind == "trigger_3d" ? CLS_TRIGGER : CLS_PROP;
}

Dictionary StudioScene3DEditor::_target_dict(Target p_target) const {
	switch (p_target) {
		case T_SCENE:
			return scene;
		case T_ENV:
			return scene.get("environment", Dictionary());
		case T_FOG:
			return Dictionary(scene.get("environment", Dictionary())).get("fog", Dictionary());
		default:
			return _selected();
	}
}

void StudioScene3DEditor::_set_dirty(bool p_dirty) {
	if (dirty == p_dirty) {
		return;
	}
	dirty = p_dirty;
	if (dirty_callback.is_valid()) {
		dirty_callback.call();
	}
}

void StudioScene3DEditor::_set_status(const String &p_text) {
	status_label->set_text(p_text);
}

real_t StudioScene3DEditor::_grid() const {
	return GRID_SNAP_VALUES[CLAMP(grid_snap_option->get_selected(), 0, GRID_SNAP_COUNT - 1)];
}

real_t StudioScene3DEditor::_angle_snap() const {
	return ANGLE_SNAP_VALUES[CLAMP(rotation_snap_option->get_selected(), 0, 1)];
}

String StudioScene3DEditor::_unique_object_id() const {
	const Array objects = _array("objects");
	for (int n = 1;; n++) {
		const String id = vformat("obj_%d", n);
		bool taken = false;
		for (int i = 0; i < objects.size(); i++) {
			taken = taken || String(Dictionary(objects[i]).get("id", "")) == id;
		}
		if (!taken) {
			return id;
		}
	}
}

// Where new items go: the ground point under the middle of the viewport, snapped to the grid.
Vector3 StudioScene3DEditor::_placement_point() const {
	const Point2 center = viewport->get_size() * 0.5;
	const Vector3 origin = viewport->get_ray_origin(center);
	const Vector3 dir = viewport->get_ray_direction(center);
	Vector3 hit;
	if (Plane(Vector3(0, 1, 0), 0).intersects_ray(origin, dir, &hit)) {
		return Vector3(Math::snapped(hit.x, _grid()), 0, Math::snapped(hit.z, _grid()));
	}
	return Vector3();
}

// ---------------------------------------------------------------------------------------------
// Undo.

void StudioScene3DEditor::_push_undo(const String &p_key) {
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	if (!p_key.is_empty() && p_key == last_undo_key && now - last_undo_ticks < UNDO_COALESCE_MSEC_3D) {
		last_undo_ticks = now;
		return;
	}
	last_undo_key = p_key;
	last_undo_ticks = now;
	undo_stack.push_back(scene.duplicate(true));
	if (undo_stack.size() > UNDO_LIMIT_3D) {
		undo_stack.remove_at(0);
	}
	redo_stack.clear();
	_update_undo_buttons();
}

void StudioScene3DEditor::_restore(const Dictionary &p_scene) {
	scene = p_scene;
	last_undo_key = String();
	_set_dirty(true);
	_validate_selection();
	_rebuild_tree();
	_fill_fields();
	_rebuild_world();
	_update_undo_buttons();
}

void StudioScene3DEditor::_undo() {
	if (undo_stack.is_empty() || !scene_open) {
		return;
	}
	redo_stack.push_back(scene.duplicate(true));
	const Dictionary snapshot = undo_stack[undo_stack.size() - 1];
	undo_stack.remove_at(undo_stack.size() - 1);
	_restore(snapshot);
}

void StudioScene3DEditor::_redo() {
	if (redo_stack.is_empty() || !scene_open) {
		return;
	}
	undo_stack.push_back(scene.duplicate(true));
	const Dictionary snapshot = redo_stack[redo_stack.size() - 1];
	redo_stack.remove_at(redo_stack.size() - 1);
	_restore(snapshot);
}

void StudioScene3DEditor::_update_undo_buttons() {
	undo_button->set_disabled(undo_stack.is_empty());
	redo_button->set_disabled(redo_stack.is_empty());
}

// ---------------------------------------------------------------------------------------------
// Files.

void StudioScene3DEditor::_refresh_scene_list() {
	scene_list->clear();
	PackedStringArray files = DirAccess::get_files_at(area_folder);
	files.sort();
	for (const String &file : files) {
		if (file.get_extension().to_lower() != "json") {
			continue;
		}
		const String path = area_folder.path_join(file);
		const Dictionary info = StudioAreas::read(path);
		if (!is_3d(info)) {
			continue;
		}
		const int index = scene_list->add_item(String(info.get("title", "")).is_empty() ? file.get_basename() : vformat("%s (%s)", String(info["title"]), file.get_basename()));
		scene_list->set_item_metadata(index, path);
		if (path == loaded_path) {
			scene_list->select(index);
		}
	}
}

void StudioScene3DEditor::refresh() {
	_refresh_scene_list();
	bounds_cache.clear();
	_load_choice_lists();
	if (scene_open) {
		_fill_fields();
		_rebuild_world(); // A prop or character edited on another tab shows its new look.
	}
}

void StudioScene3DEditor::_scene_list_selected(int p_index) {
	open_scene(String(scene_list->get_item_metadata(p_index)));
}

void StudioScene3DEditor::reveal(const String &p_path, const String &p_kind_key, const String &p_id) {
	if (scene_open && loaded_path == p_path) {
		pending_reveal_kind = p_kind_key;
		pending_reveal_id = p_id;
		_apply_pending_reveal();
		return;
	}
	open_scene(p_path); // Clears any earlier pending reveal.
	pending_reveal_kind = p_kind_key;
	pending_reveal_id = p_id;
	if (scene_open && loaded_path == p_path) {
		_apply_pending_reveal(); // It opened right away (no unsaved edits to ask about).
	}
}

// Selects and frames the object or Camera Angle Marker a reveal() asked for, once its file is open.
void StudioScene3DEditor::_apply_pending_reveal() {
	const String reveal_kind = pending_reveal_kind;
	const String reveal_id = pending_reveal_id;
	pending_reveal_kind = String();
	pending_reveal_id = String();
	if (reveal_id.is_empty() || !scene_open) {
		return;
	}
	const bool is_marker = reveal_kind == "marker";
	const Array items = is_marker ? Array(_camera().get("markers", Array())) : _array("objects");
	for (int i = 0; i < items.size(); i++) {
		if (items[i].get_type() == Variant::DICTIONARY && String(Dictionary(items[i]).get("id", "")) == reveal_id) {
			_select(is_marker ? SEL_MARKER : SEL_OBJECT, i);
			_frame_selection();
			return;
		}
	}
	_set_status(vformat(TTR("%s has no %s with the ID %s."), loaded_path.get_file(), is_marker ? TTR("Camera Angle Marker") : TTR("object"), reveal_id));
}

void StudioScene3DEditor::set_area_folder(const String &p_folder, const String &p_kind) {
	area_folder = p_folder;
	area_kind = p_kind;
	const bool is_map = area_kind == "map";
	list_heading->set_text(is_map ? TTR("3D Maps") : TTR("3D Scenes"));
	new_area_button->set_tooltip_text(is_map ? TTR("Make a new 3D map (free movement, a high camera, a 1 m grid).") : TTR("Make a new 3D scene."));
	delete_area_button->set_tooltip_text(is_map ? TTR("Move the selected 3D map file to the system trash.") : TTR("Move the selected 3D scene file to the system trash."));
	convert_button->set_visible(!is_map); // Converting works on 2D scenes, not tile maps.
	new_dialog->set_title(is_map ? TTR("New 3D Map") : TTR("New 3D Scene"));
	new_id_edit->set_placeholder(is_map ? String("rm_ch01_map_town") : String("rm_ch01_scene_street"));
	grid_snap_option->select(is_map ? GRID_SNAP_COUNT - 1 : 1);
	if (is_visible_in_tree()) {
		refresh();
	}
}

void StudioScene3DEditor::open_scene(const String &p_path) {
	pending_reveal_kind = String();
	pending_reveal_id = String();
	pending_open_path = p_path;
	pending_new = false;
	if (dirty && p_path != loaded_path) {
		discard_dialog->set_text(vformat(TTR("%s has unsaved changes. Discard them?"), loaded_path.get_file()));
		discard_dialog->popup_centered();
		return;
	}
	_discard_confirmed();
}

void StudioScene3DEditor::_discard_confirmed() {
	if (pending_new) {
		pending_new = false;
		new_dialog->popup_centered();
		return;
	}
	const String path = pending_open_path;
	pending_open_path = String();
	_open_file(path);
}

void StudioScene3DEditor::_open_file(const String &p_path) {
	const Dictionary info = StudioAreas::read(p_path);
	if (info.is_empty() || !is_3d(info)) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("%s isn't a 3D scene."), p_path));
		_refresh_scene_list();
		return;
	}
	scene = normalize(info);
	loaded_path = p_path;
	scene_open = true;
	undo_stack.clear();
	redo_stack.clear();
	last_undo_key = String();
	selection.clear();
	sel_type = SEL_NONE;
	sel_index = -1;
	_set_dirty(false);
	inspector->set_visible(true);
	bounds_cache.clear();
	_load_choice_lists();
	_rebuild_tree();
	_fill_fields();
	_rebuild_world();
	_update_undo_buttons();
	_refresh_scene_list();
	// Frame the camera, the markers and the objects.
	AABB view(get_vec3(_camera(), "position"), Vector3());
	const Array objects = _array("objects");
	for (int i = 0; i < objects.size(); i++) {
		view.expand_to(get_vec3(objects[i], "position"));
	}
	viewport->frame_aabb(view.grow(1.5));
	_set_status(vformat(TTR("Opened %s."), p_path));
	_apply_pending_reveal(); // A Problem Checker reveal that waited for the discard question.
}

void StudioScene3DEditor::_close_scene() {
	scene_open = false;
	scene = Dictionary();
	loaded_path = String();
	selection.clear();
	sel_type = SEL_NONE;
	sel_index = -1;
	inspector->set_visible(false);
	weather_fx.detach();
	viewport->set_prop(nullptr);
	_rebuild_tree();
	_set_dirty(false);
}

bool StudioScene3DEditor::_save() {
	if (!scene_open) {
		return true;
	}
	const String id = String(scene.get("id", ""));
	if (id.is_empty() || !id.is_valid_ascii_identifier()) {
		EditorNode::get_singleton()->show_warning(TTR("The scene's ID isn't valid."));
		return false;
	}
	if (!DirAccess::dir_exists_absolute(area_folder)) {
		DirAccess::make_dir_recursive_absolute(area_folder);
	}
	const String path = area_folder.path_join(id + ".json");
	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE, &err);
	if (file.is_null() || !file->store_string(JSON::stringify(scene, "\t", false) + "\n")) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't write %s."), path));
		return false;
	}
	file.unref();
	loaded_path = path;
	_set_dirty(false);
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->scan();
	}
	_refresh_scene_list();
	_set_status(vformat(TTR("Saved %s."), path));
	return true;
}

void StudioScene3DEditor::_save_pressed() {
	_save();
}

bool StudioScene3DEditor::save_if_dirty(String &r_summary) {
	if (!dirty) {
		return true;
	}
	if (!_save()) {
		return false;
	}
	r_summary = vformat(TTR("3D scene %s saved."), String(scene.get("id", "")));
	return true;
}

void StudioScene3DEditor::_new_pressed() {
	pending_new = true;
	if (dirty) {
		discard_dialog->set_text(vformat(TTR("%s has unsaved changes. Discard them?"), loaded_path.get_file()));
		discard_dialog->popup_centered();
		return;
	}
	_discard_confirmed();
}

void StudioScene3DEditor::_new_confirmed() {
	const String id = new_id_edit->get_text().strip_edges();
	if (id.is_empty() || !id.is_valid_ascii_identifier() || id != id.to_lower()) {
		EditorNode::get_singleton()->show_warning(TTR("Use a lowercase ID with letters, digits and underscores, such as rm_ch01_scene_street."));
		return;
	}
	const String path = area_folder.path_join(id + ".json");
	if (FileAccess::exists(path)) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("%s already exists."), path));
		return;
	}
	scene = area_kind == "map" ? default_map(id, id) : default_scene(id, id);
	loaded_path = String();
	scene_open = true;
	undo_stack.clear();
	redo_stack.clear();
	selection.clear();
	sel_type = SEL_NONE;
	sel_index = -1;
	inspector->set_visible(true);
	_set_dirty(false);
	if (_save()) {
		_rebuild_tree();
		_fill_fields();
		_rebuild_world();
		_update_undo_buttons();
		viewport->frame_aabb(AABB(Vector3(-4, 0, -2), Vector3(8, 3, 10)));
	}
}

void StudioScene3DEditor::_convert_pressed() {
	convert_option->clear();
	convert_paths.clear();
	PackedStringArray files = DirAccess::get_files_at("res://scenes");
	files.sort();
	for (const String &file : files) {
		if (file.get_extension().to_lower() != "json") {
			continue;
		}
		const String path = String("res://scenes").path_join(file);
		const Dictionary info = StudioAreas::read(path);
		if (!info.is_empty() && !is_3d(info)) {
			convert_option->add_item(file.get_basename());
			convert_paths.push_back(path);
		}
	}
	if (convert_paths.is_empty()) {
		EditorNode::get_singleton()->show_warning(TTR("There are no 2D scenes to convert."));
		return;
	}
	convert_dialog->popup_centered();
}

void StudioScene3DEditor::_convert_confirmed() {
	const int selected_index = convert_option->get_selected();
	if (selected_index < 0 || selected_index >= convert_paths.size()) {
		return;
	}
	const Dictionary source = StudioAreas::read(convert_paths[selected_index]);
	const String base = convert_paths[selected_index].get_file().get_basename();
	String id = base + "_3d";
	for (int n = 2; FileAccess::exists(String("res://scenes").path_join(id + ".json")); n++) {
		id = vformat("%s_3d_%d", base, n);
	}
	scene = convert_from_2d(source, id);
	loaded_path = String();
	scene_open = true;
	undo_stack.clear();
	redo_stack.clear();
	selection.clear();
	sel_type = SEL_NONE;
	sel_index = -1;
	inspector->set_visible(true);
	_set_dirty(false);
	if (_save()) {
		_rebuild_tree();
		_fill_fields();
		_rebuild_world();
		_update_undo_buttons();
		viewport->frame_aabb(AABB(Vector3(-8, 0, -3), Vector3(16, 4, 12)));
		_set_status(vformat(TTR("Converted %s to %s. The 2D scene is unchanged; layers aren't converted."), base, id));
	}
}

void StudioScene3DEditor::_delete_pressed() {
	const PackedInt32Array picked = scene_list->get_selected_items();
	if (picked.is_empty()) {
		return;
	}
	delete_path = String(scene_list->get_item_metadata(picked[0]));
	delete_dialog->set_text(vformat(TTR("Delete %s? The file is moved to the system trash."), delete_path));
	delete_dialog->popup_centered();
}

void StudioScene3DEditor::_delete_confirmed() {
	if (delete_path.is_empty()) {
		return;
	}
	const String absolute = ProjectSettings::get_singleton()->globalize_path(delete_path);
	Error err = OS::get_singleton()->move_to_trash(absolute);
	if (err != OK) {
		err = DirAccess::remove_absolute(absolute);
	}
	if (err != OK) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't delete %s (error %d)."), delete_path, err));
		return;
	}
	if (delete_path == loaded_path) {
		_close_scene();
	}
	delete_path = String();
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->scan();
	}
	_refresh_scene_list();
}

// ---------------------------------------------------------------------------------------------
// World and selection.

AABB StudioScene3DEditor::_object_bounds(const Dictionary &p_object) const {
	if (is_box_kind(String(p_object.get("kind", "")))) {
		return object_local_bounds(p_object);
	}
	const String key = vformat("%s|%s|%s|%s|%s|%s|%d", String(p_object.get("kind", "")), String(p_object.get("prop_id", "")), String(p_object.get("texture_path", "")), String(p_object.get("pixel_size", "")), String(p_object.get("character_id", "")), uses_rpg_sheet(scene) ? "rpg" : "side", int64_t(p_object.get("prop", Variant()).hash()));
	if (bounds_cache.has(key)) {
		return bounds_cache[key];
	}
	const AABB bounds = object_local_bounds(p_object, scene);
	bounds_cache[key] = bounds;
	return bounds;
}

// The first player_spawn mirrors its [x, z] into scene["start"], for older tooling.
void StudioScene3DEditor::_sync_start() {
	const Array objects = _array("objects");
	for (int i = 0; i < objects.size(); i++) {
		const Dictionary object = objects[i];
		if (String(object.get("kind", "")) == "player_spawn") {
			const Vector3 position = get_vec3(object, "position");
			Dictionary start;
			start["x"] = Math::snapped(position.x, 0.0001);
			start["z"] = Math::snapped(position.z, 0.0001);
			scene["start"] = start;
			return;
		}
	}
	scene.erase("start");
}

void StudioScene3DEditor::_after_edit(bool p_rebuild_tree) {
	_sync_start();
	_set_dirty(true);
	if (p_rebuild_tree) {
		_rebuild_tree();
	}
	_fill_fields();
	_rebuild_world();
}

void StudioScene3DEditor::_rebuild_world() {
	if (!scene_open) {
		return;
	}
	BuildOptions options;
	options.editor = true;
	options.show_camera = !camera_mode;
	weather_fx.detach(); // The emitters go with the old world.
	Node3D *world = build(scene, options);
	viewport->set_prop(world);
	viewport->set_environment_override(make_environment(scene));
	_update_selection_box();
	_apply_camera_mode();
	// The scene's starting weather, live in the viewport.
	weather_fx.attach(world);
	weather_fx.update(0, _weather_focus());
	weather_fx.set_weather(StudioWeather3D::scene_default(scene), 0);
}

// In front of the viewport camera, at the Player Spawn's distance and height.
Vector3 StudioScene3DEditor::_weather_focus() const {
	Vector3 target;
	const Array objects = scene.get("objects", Array());
	for (int i = 0; i < objects.size(); i++) {
		const Dictionary object = objects[i];
		if (String(object.get("kind", "")) == "player_spawn") {
			target = get_vec3(object, "position");
			break;
		}
	}
	return StudioWeather3D::view_focus(viewport->get_camera_transform(), target);
}

// Outlines every selected item (the primary one brighter), in world space.
void StudioScene3DEditor::_update_selection_box() {
	Ref<ImmediateMesh> outline;
	outline.instantiate();
	bool any = false;
	for (const Vector2i &entry : selection) {
		const SelectionType type = SelectionType(entry.x);
		if (type == SEL_CAMERA || _item(type, entry.y).is_empty()) {
			continue;
		}
		const bool primary = type == sel_type && entry.y == sel_index;
		const Color color = primary ? Color(1.0, 0.85, 0.25) : Color(1.0, 0.65, 0.2, 0.8);
		Vector3 corners[8];
		if (type == SEL_OBJECT) {
			const Dictionary item = _item(type, entry.y);
			const Transform3D xf = object_transform(item);
			const AABB box = _object_bounds(item);
			for (int i = 0; i < 8; i++) {
				corners[i] = xf.xform(box.get_endpoint(i));
			}
		} else {
			const AABB box = _world_bounds(type, entry.y);
			for (int i = 0; i < 8; i++) {
				corners[i] = box.get_endpoint(i);
			}
		}
		if (!any) {
			outline->surface_begin(Mesh::PRIMITIVE_LINES);
			any = true;
		}
		for (int i = 0; i < 8; i++) {
			for (int bit = 1; bit <= 4; bit <<= 1) {
				const int j = i ^ bit;
				if (j > i) {
					outline->surface_set_color(color);
					outline->surface_add_vertex(corners[i]);
					outline->surface_set_color(color);
					outline->surface_add_vertex(corners[j]);
				}
			}
		}
	}
	if (any) {
		outline->surface_end();
	}
	selection_box->set_transform(Transform3D());
	selection_box->set_mesh(outline);
	gizmo.update();
}

void StudioScene3DEditor::_apply_camera_mode() {
	if (!camera_mode) {
		viewport->clear_camera_override();
		return;
	}
	const Dictionary item = sel_type == SEL_MARKER ? _item(SEL_MARKER, sel_index) : _camera();
	viewport->set_camera_override(item_transform(item), double(item.get("fov", 30.0)));
}

void StudioScene3DEditor::_set_camera_mode(bool p_camera_mode) {
	camera_mode = p_camera_mode;
	camera_mode_button->set_pressed_no_signal(camera_mode);
	free_roam_button->set_pressed_no_signal(!camera_mode);
	_update_aspect();
	_rebuild_world();
	_set_status(camera_mode ? TTR("Camera Mode: rendering through the scene camera (or the selected Camera Angle Marker).") : TTR("Free Roam Mode: hold the right mouse button and use W A S D, Q / E and Shift to fly."));
}

void StudioScene3DEditor::_update_aspect() {
	const Size2 size = viewport_host->get_size();
	aspect->set_ratio(camera_mode ? 16.0 / 9.0 : MAX(size.x / MAX(size.y, 1.0), 0.1));
}

void StudioScene3DEditor::_rebuild_tree() {
	updating_tree = true;
	item_tree->clear();
	TreeItem *root = item_tree->create_item();
	if (scene_open) {
		auto add_group = [&](const String &p_title) {
			TreeItem *group = item_tree->create_item(root);
			group->set_text(0, p_title);
			group->set_selectable(0, false);
			return group;
		};
		auto add_item = [&](TreeItem *p_parent, const String &p_text, SelectionType p_type, int p_index) {
			TreeItem *item = item_tree->create_item(p_parent);
			item->set_text(0, p_text);
			Array meta;
			meta.push_back(int(p_type));
			meta.push_back(p_index);
			item->set_metadata(0, meta);
		};
		TreeItem *camera_group = add_group(TTR("Camera"));
		add_item(camera_group, TTR("Scene Camera"), SEL_CAMERA, 0);
		const Array markers = _camera().get("markers", Array());
		for (int i = 0; i < markers.size(); i++) {
			add_item(camera_group, vformat(TTR("Marker: %s"), String(Dictionary(markers[i]).get("name", ""))), SEL_MARKER, i);
		}
		TreeItem *light_group = add_group(TTR("Lights"));
		const Array lights = _array("lights");
		for (int i = 0; i < lights.size(); i++) {
			const Dictionary light = lights[i];
			add_item(light_group, vformat("%s (%s)", String(light.get("name", "")), String(light.get("type", ""))), SEL_LIGHT, i);
		}
		TreeItem *object_group = add_group(TTR("Objects"));
		const Array objects = _array("objects");
		for (int i = 0; i < objects.size(); i++) {
			const Dictionary object = objects[i];
			add_item(object_group, vformat("%s (%s)", String(object.get("name", "")), String(object.get("kind", ""))), SEL_OBJECT, i);
		}
	}
	updating_tree = false;
	_sync_tree_selection();
}

void StudioScene3DEditor::_sync_tree_selection() {
	updating_tree = true;
	item_tree->deselect_all();
	TreeItem *root = item_tree->get_root();
	if (root) {
		for (int g = 0; g < root->get_child_count(); g++) {
			TreeItem *group = root->get_child(g);
			for (int i = 0; i < group->get_child_count(); i++) {
				TreeItem *child = group->get_child(i);
				const Array meta = child->get_metadata(0);
				if (meta.size() == 2 && _is_selected(SelectionType(int(meta[0])), int(meta[1]))) {
					child->select(0);
				}
			}
		}
	}
	updating_tree = false;
}

// The hierarchy's own clicks (Ctrl / Shift for several). The clicked item becomes the primary one.
void StudioScene3DEditor::_tree_multi_selected(Object *p_item, int p_column, bool p_selected) {
	if (updating_tree) {
		return;
	}
	Vector<Vector2i> items;
	Vector2i clicked(SEL_NONE, -1);
	for (TreeItem *item = item_tree->get_next_selected(nullptr); item; item = item_tree->get_next_selected(item)) {
		const Array meta = item->get_metadata(0);
		if (meta.size() != 2) {
			continue;
		}
		const Vector2i entry = Vector2i(int(meta[0]), int(meta[1]));
		if (item == Object::cast_to<TreeItem>(p_item) && p_selected) {
			clicked = entry;
		} else {
			items.push_back(entry);
		}
	}
	if (clicked.x != SEL_NONE) {
		items.push_back(clicked);
	}
	selection = items;
	sel_type = items.is_empty() ? SEL_NONE : SelectionType(items[items.size() - 1].x);
	sel_index = items.is_empty() ? -1 : items[items.size() - 1].y;
	_fill_fields();
	_update_selection_box();
	if (camera_mode) {
		_apply_camera_mode();
	}
}

void StudioScene3DEditor::_select(SelectionType p_type, int p_index) {
	Vector<Vector2i> items;
	if (p_type != SEL_NONE && !_item(p_type, p_index).is_empty()) {
		items.push_back(Vector2i(p_type, p_index));
	}
	_set_selection(items);
}

void StudioScene3DEditor::_set_selection(const Vector<Vector2i> &p_items) {
	selection = p_items;
	sel_type = selection.is_empty() ? SEL_NONE : SelectionType(selection[selection.size() - 1].x);
	sel_index = selection.is_empty() ? -1 : selection[selection.size() - 1].y;
	_sync_tree_selection();
	_fill_fields();
	_update_selection_box();
	if (camera_mode) {
		_apply_camera_mode();
	}
}

void StudioScene3DEditor::_toggle_selected(SelectionType p_type, int p_index) {
	Vector<Vector2i> items = selection;
	const int at = items.find(Vector2i(p_type, p_index));
	if (at >= 0) {
		items.remove_at(at);
	} else {
		items.push_back(Vector2i(p_type, p_index));
	}
	_set_selection(items);
}

bool StudioScene3DEditor::_is_selected(SelectionType p_type, int p_index) const {
	return selection.has(Vector2i(p_type, p_index));
}

// Drops entries that no longer exist (after undo, redo or deletes).
void StudioScene3DEditor::_validate_selection() {
	Vector<Vector2i> kept;
	for (const Vector2i &entry : selection) {
		if (!_item(SelectionType(entry.x), entry.y).is_empty()) {
			kept.push_back(entry);
		}
	}
	selection = kept;
	sel_type = selection.is_empty() ? SEL_NONE : SelectionType(selection[selection.size() - 1].x);
	sel_index = selection.is_empty() ? -1 : selection[selection.size() - 1].y;
}

AABB StudioScene3DEditor::_world_bounds(SelectionType p_type, int p_index) const {
	const Dictionary item = _item(p_type, p_index);
	if (item.is_empty()) {
		return AABB();
	}
	if (p_type == SEL_OBJECT) {
		return object_transform(item).xform(_object_bounds(item));
	}
	return AABB(get_vec3(item, "position") - Vector3(0.3, 0.3, 0.3), Vector3(0.6, 0.6, 0.6));
}

// Box select: an item is picked when its projected screen rectangle overlaps the marquee, or its centre
// falls inside it. Points behind the camera are ignored.
void StudioScene3DEditor::_box_select() {
	const Rect2 rect = Rect2(marquee_from, Vector2()).expand(marquee_to);
	const Camera3D *cam = viewport->get_camera();
	Vector<Vector2i> items = marquee_additive ? selection : Vector<Vector2i>();
	auto consider = [&](SelectionType p_type, int p_index) {
		const AABB box = _world_bounds(p_type, p_index);
		bool any = false;
		Rect2 screen;
		for (int i = 0; i < 8; i++) {
			const Vector3 corner = box.get_endpoint(i);
			if (cam->is_position_behind(corner)) {
				continue;
			}
			const Point2 point = cam->unproject_position(corner);
			screen = any ? screen.expand(point) : Rect2(point, Vector2());
			any = true;
		}
		if (!any) {
			return;
		}
		const Vector3 center = box.get_center();
		const bool center_inside = !cam->is_position_behind(center) && rect.has_point(cam->unproject_position(center));
		const Vector2i entry(p_type, p_index);
		if ((screen.intersects(rect, true) || center_inside) && !items.has(entry)) {
			items.push_back(entry);
		}
	};
	const Array objects = _array("objects");
	for (int i = 0; i < objects.size(); i++) {
		consider(SEL_OBJECT, i);
	}
	const Array lights = _array("lights");
	for (int i = 0; i < lights.size(); i++) {
		consider(SEL_LIGHT, i);
	}
	const Array markers = _camera().get("markers", Array());
	for (int i = 0; i < markers.size(); i++) {
		consider(SEL_MARKER, i);
	}
	_set_selection(items);
}

void StudioScene3DEditor::_draw_marquee() {
	if (!marquee_active) {
		return;
	}
	const Rect2 rect = Rect2(marquee_from, Vector2()).expand(marquee_to);
	marquee_overlay->draw_rect(rect, Color(0.4, 0.6, 1.0, 0.15), true);
	marquee_overlay->draw_rect(rect, Color(0.5, 0.7, 1.0, 0.9), false, 1.0);
}

bool StudioScene3DEditor::_pick(const Point2 &p_pos, SelectionType &r_type, int &r_index) const {
	const Vector3 origin = viewport->get_ray_origin(p_pos);
	const Vector3 dir = viewport->get_ray_direction(p_pos);
	real_t best = Math::INF;
	bool found = false;
	auto test_box = [&](const Transform3D &p_xf, const AABB &p_box, SelectionType p_type, int p_index) {
		const Transform3D inverse = p_xf.affine_inverse();
		Vector3 clip;
		bool inside = false;
		if (p_box.find_intersects_ray(inverse.xform(origin), inverse.basis.xform(dir), inside, &clip)) {
			const real_t distance = origin.distance_to(p_xf.xform(clip));
			if (distance < best) {
				best = distance;
				r_type = p_type;
				r_index = p_index;
				found = true;
			}
		}
	};
	const Array objects = _array("objects");
	for (int i = 0; i < objects.size(); i++) {
		const Dictionary object = objects[i];
		if (String(object.get("kind", "")) != "crowd_zone_3d") {
			test_box(object_transform(object), _object_bounds(object), SEL_OBJECT, i);
		}
	}
	const Array lights = _array("lights");
	for (int i = 0; i < lights.size(); i++) {
		const Dictionary light = lights[i];
		test_box(item_transform(light), AABB(Vector3(-0.25, -0.25, -0.25), Vector3(0.5, 0.5, 0.5)), SEL_LIGHT, i);
	}
	const Array markers = _camera().get("markers", Array());
	for (int i = 0; i < markers.size(); i++) {
		const Dictionary marker = markers[i];
		test_box(item_transform(marker), AABB(Vector3(-0.3, -0.25, -0.3), Vector3(0.6, 0.5, 0.6)), SEL_MARKER, i);
	}
	if (!camera_mode) {
		test_box(item_transform(_camera()), AABB(Vector3(-0.35, -0.3, -0.45), Vector3(0.7, 0.6, 0.9)), SEL_CAMERA, 0);
	}
	// Crowd zones are large boxes around other things: picked only when nothing else is under the mouse.
	for (int i = 0; i < objects.size() && !found; i++) {
		const Dictionary object = objects[i];
		if (String(object.get("kind", "")) == "crowd_zone_3d") {
			test_box(object_transform(object), _object_bounds(object), SEL_OBJECT, i);
		}
	}
	return found;
}

void StudioScene3DEditor::_set_gizmo_mode(int p_mode) {
	const int mode = CLAMP(p_mode, 0, 3);
	for (int i = 0; i < 4; i++) {
		mode_buttons[i]->set_pressed_no_signal(i == mode);
	}
	gizmo.set_mode(StudioGizmo3D::Mode(mode));
}

// Left button: gizmo handles first, then click to select (Shift+click adds or removes), or drag on empty
// space to box-select (Shift adds). The right button and the fly keys belong to StudioPropViewport.
void StudioScene3DEditor::_viewport_input(const Ref<InputEvent> &p_event) {
	if (!scene_open) {
		return;
	}
	gizmo.set_snaps(_grid(), _angle_snap());
	Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid()) {
		if (button->get_button_index() != MouseButton::LEFT) {
			return;
		}
		if (gizmo.handle_button(button)) {
			viewport->accept_event();
			return;
		}
		if (button->is_pressed()) {
			SelectionType type = SEL_NONE;
			int index = -1;
			const bool shift = button->is_shift_pressed();
			marquee_pending = false;
			marquee_active = false;
			if (_pick(button->get_position(), type, index)) {
				if (shift) {
					_toggle_selected(type, index);
				} else if (_is_selected(type, index)) {
					Vector<Vector2i> items = selection; // Keep the group; this one becomes the primary.
					items.erase(Vector2i(type, index));
					items.push_back(Vector2i(type, index));
					_set_selection(items);
				} else {
					_select(type, index);
				}
			} else {
				marquee_pending = true;
				marquee_additive = shift;
				marquee_from = button->get_position();
				marquee_to = marquee_from;
			}
		} else {
			if (marquee_active) {
				_box_select();
			} else if (marquee_pending && !marquee_additive) {
				_select(SEL_NONE, -1);
			}
			marquee_pending = false;
			marquee_active = false;
			marquee_overlay->queue_redraw();
		}
		viewport->accept_event();
		return;
	}
	Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid()) {
		if (gizmo.handle_motion(motion)) {
			viewport->accept_event();
			return;
		}
		if (marquee_pending && motion->get_button_mask().has_flag(MouseButtonMask::LEFT)) {
			marquee_to = motion->get_position();
			if (!marquee_active && marquee_from.distance_to(marquee_to) > 4.0) {
				marquee_active = true;
			}
			if (marquee_active) {
				marquee_overlay->queue_redraw();
			}
			viewport->accept_event();
		}
		return;
	}
	// Tab is a focus key in the GUI, so the viewport takes it here before the shortcut pass.
	Ref<InputEventKey> key = p_event;
	if (key.is_valid() && key->is_pressed() && !key->is_echo() && key->get_keycode() == Key::TAB && !key->is_command_or_control_pressed() && !viewport->is_flying()) {
		_set_camera_mode(!camera_mode);
		viewport->accept_event();
	}
}

void StudioScene3DEditor::shortcut_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed() || key->is_echo() || !scene_open || !is_visible_in_tree() || viewport->is_flying() || StudioGizmo3D::text_field_has_focus(get_viewport())) {
		return;
	}
	const Key code = key->get_keycode();
	const bool command = key->is_command_or_control_pressed();
	bool handled = true;
	if (command && code == Key::D) {
		_duplicate_selected();
	} else if (command && code == Key::C) {
		_copy_selected();
	} else if (command && code == Key::V) {
		_paste();
	} else if (command && code == Key::Z) {
		if (key->is_shift_pressed()) {
			_redo();
		} else {
			_undo();
		}
	} else if (command && code == Key::Y) {
		_redo();
	} else if (command) {
		handled = false;
	} else if (code == Key::KEY_DELETE || code == Key::BACKSPACE) {
		_delete_selected();
	} else if (code == Key::V) {
		_set_gizmo_mode(StudioGizmo3D::MODE_SELECT);
	} else if (code == Key::ESCAPE) {
		if (gizmo.get_mode() == StudioGizmo3D::MODE_SELECT) {
			_select(SEL_NONE, -1);
		} else {
			_set_gizmo_mode(StudioGizmo3D::MODE_SELECT);
		}
	} else if (code == Key::M) {
		_set_gizmo_mode(StudioGizmo3D::MODE_MOVE);
	} else if (code == Key::E) {
		_set_gizmo_mode(StudioGizmo3D::MODE_SCALE);
	} else if (code == Key::R) {
		_set_gizmo_mode(StudioGizmo3D::MODE_ROTATE);
	} else if (code == Key::F) {
		_frame_selection();
	} else if (code == Key::END) {
		_snap_to_floor();
	} else if (code == Key::TAB) {
		_set_camera_mode(!camera_mode);
	} else {
		handled = false;
	}
	if (handled) {
		get_viewport()->set_input_as_handled();
	}
}

// ---------------------------------------------------------------------------------------------
// Gizmo host.

StudioGizmo3D::State StudioScene3DEditor::gizmo_get_state() const {
	StudioGizmo3D::State state;
	const Dictionary item = _selected();
	if (item.is_empty()) {
		return state;
	}
	state.valid = true;
	state.position = get_vec3(item, "position");
	state.rotation_deg = get_vec3(item, "rotation_deg");
	if (sel_type != SEL_OBJECT) {
		state.scalable = false;
	} else if (is_box_kind(String(item.get("kind", "")))) {
		state.size = get_vec3(item, "size", Vector3(1, 2, 1));
		state.extent = state.size;
	} else {
		state.size = get_vec3(item, "scale", Vector3(1, 1, 1));
		state.extent = _object_bounds(item).size * state.size;
		state.relative = true;
		state.centered = false;
	}
	return state;
}

static Basis _degrees_basis(const Vector3 &p_degrees) {
	return Basis::from_euler(Vector3(Math::deg_to_rad(p_degrees.x), Math::deg_to_rad(p_degrees.y), Math::deg_to_rad(p_degrees.z)));
}

static Vector3 _basis_degrees(const Basis &p_basis) {
	const Vector3 euler = p_basis.orthonormalized().get_euler();
	return Vector3(Math::rad_to_deg(euler.x), Math::rad_to_deg(euler.y), Math::rad_to_deg(euler.z));
}

// The primary item takes the gizmo's state; the rest of the selection follows: Move adds the same offset,
// Rotate turns them about the primary's position, Scale multiplies each one's own scale or size in place.
void StudioScene3DEditor::gizmo_set_state(const StudioGizmo3D::State &p_state) {
	const StudioGizmo3D::Mode mode = gizmo.get_mode();
	const Vector3 offset = p_state.position - group_start_state.position;
	const Basis turn = _degrees_basis(p_state.rotation_deg) * _degrees_basis(group_start_state.rotation_deg).inverse();
	// Milestone 3 QoL: where the selected objects were, so trigger volumes attached to them can follow.
	HashMap<String, Vector3> moved_from;
	for (const Vector2i &entry : selection) {
		if (entry.x == SEL_OBJECT) {
			const Dictionary object = _item(SEL_OBJECT, entry.y);
			moved_from[String(object.get("id", ""))] = get_vec3(object, "position");
		}
	}
	for (int k = 0; k < selection.size() && k < group_start_items.size(); k++) {
		const SelectionType type = SelectionType(selection[k].x);
		Dictionary item = _item(type, selection[k].y);
		if (item.is_empty()) {
			continue;
		}
		const Dictionary start_item = group_start_items[k];
		const String size_key = is_box_kind(String(item.get("kind", ""))) ? "size" : "scale";
		if (type == sel_type && selection[k].y == sel_index) {
			set_vec3(item, "position", p_state.position);
			set_vec3(item, "rotation_deg", p_state.rotation_deg);
			if (type == SEL_OBJECT && p_state.scalable) {
				set_vec3(item, size_key, p_state.size);
			}
			continue;
		}
		const Vector3 start_position = get_vec3(start_item, "position");
		if (mode == StudioGizmo3D::MODE_MOVE) {
			set_vec3(item, "position", start_position + offset);
		} else if (mode == StudioGizmo3D::MODE_ROTATE) {
			set_vec3(item, "position", group_start_state.position + turn.xform(start_position - group_start_state.position));
			set_vec3(item, "rotation_deg", _basis_degrees(turn * _degrees_basis(get_vec3(start_item, "rotation_deg"))));
		} else if (mode == StudioGizmo3D::MODE_SCALE && type == SEL_OBJECT) {
			const Vector3 start_size = group_start_state.size;
			const Vector3 ratio(p_state.size.x / MAX(start_size.x, 0.0001), p_state.size.y / MAX(start_size.y, 0.0001), p_state.size.z / MAX(start_size.z, 0.0001));
			const Vector3 own = get_vec3(start_item, size_key, size_key == "size" ? Vector3(1, 2, 1) : Vector3(1, 1, 1));
			set_vec3(item, size_key, (own * ratio).maxf(0.01));
		}
	}
	// Trigger volumes attached to a moved object (attach_to) move by the same amount, unless selected too.
	const Array all_objects = _array("objects");
	for (int i = 0; i < all_objects.size(); i++) {
		Dictionary attached = all_objects[i];
		const String attach_to = String(attached.get("attach_to", ""));
		if (String(attached.get("kind", "")) != "trigger_3d" || attach_to.is_empty() || !moved_from.has(attach_to) || _is_selected(SEL_OBJECT, i)) {
			continue;
		}
		for (int j = 0; j < all_objects.size(); j++) {
			const Dictionary moved = all_objects[j];
			if (String(moved.get("id", "")) == attach_to) {
				const Vector3 delta = get_vec3(moved, "position") - moved_from[attach_to];
				set_vec3(attached, "position", get_vec3(attached, "position") + delta);
				break;
			}
		}
	}
	_after_edit(false);
}

void StudioScene3DEditor::gizmo_drag_begin() {
	_push_undo();
	group_start_state = gizmo_get_state();
	group_start_items.clear();
	for (const Vector2i &entry : selection) {
		group_start_items.push_back(_item(SelectionType(entry.x), entry.y).duplicate(true));
	}
}

// ---------------------------------------------------------------------------------------------
// Tools.

void StudioScene3DEditor::_add_object(const String &p_kind, const String &p_prop_id, const String &p_name) {
	if (!scene_open) {
		return;
	}
	const Vector3 at = _take_placement();
	Array objects = _array("objects");
	if (p_kind == "player_spawn") {
		for (int i = 0; i < objects.size(); i++) {
			if (String(Dictionary(objects[i]).get("kind", "")) == "player_spawn") {
				_select(SEL_OBJECT, i);
				_set_status(TTR("The scene already has a player spawn; it is selected."));
				return;
			}
		}
	}
	_push_undo();
	Dictionary object = default_object(p_kind);
	object["id"] = _unique_object_id();
	if (!p_prop_id.is_empty()) {
		object["prop_id"] = p_prop_id;
	}
	if (!p_name.is_empty()) {
		object["name"] = p_name;
	}
	set_vec3(object, "position", p_kind == "crowd_zone_3d" ? at + Vector3(0, 1, 0) : at); // A zone stands on the ground.
	objects.push_back(object);
	scene["objects"] = objects;
	_rebuild_tree();
	_select(SEL_OBJECT, objects.size() - 1);
	_after_edit(true);
}

void StudioScene3DEditor::_add_light(const String &p_type) {
	if (!scene_open) {
		return;
	}
	Vector3 position = _take_placement();
	_push_undo();
	Array lights = _array("lights");
	Dictionary light = default_light(p_type);
	position.y = p_type == "directional" ? 5.0 : 3.0;
	set_vec3(light, "position", position);
	lights.push_back(light);
	scene["lights"] = lights;
	_rebuild_tree();
	_select(SEL_LIGHT, lights.size() - 1);
	_after_edit(true);
}

// A Camera Angle Marker at the free-roam view (or at the scene camera in Camera Mode).
void StudioScene3DEditor::_marker_from_view() {
	if (!scene_open) {
		return;
	}
	_push_undo();
	Dictionary camera = _camera();
	Array markers = camera.get("markers", Array());
	const int number = markers.size() + 1;
	const Transform3D from = camera_mode ? item_transform(camera) : viewport->get_camera_transform();
	Dictionary marker = default_marker(vformat("marker_%d", number), from, double(camera.get("fov", 30.0)));
	marker["name"] = vformat(TTR("Angle %d"), number);
	markers.push_back(marker);
	camera["markers"] = markers;
	_rebuild_tree();
	_select(SEL_MARKER, markers.size() - 1);
	_after_edit(true);
}

void StudioScene3DEditor::_camera_from_view() {
	if (!scene_open || camera_mode) {
		return;
	}
	_push_undo();
	Dictionary camera = _camera();
	const Transform3D view = viewport->get_camera_transform();
	set_vec3(camera, "position", view.origin);
	const Vector3 euler = view.basis.orthonormalized().get_euler();
	set_vec3(camera, "rotation_deg", Vector3(Math::rad_to_deg(euler.x), Math::rad_to_deg(euler.y), Math::rad_to_deg(euler.z)));
	_after_edit(false);
}

void StudioScene3DEditor::_refresh_props() {
	prop_list->clear();
	prop_files.clear();
	const String query = prop_search->get_text().strip_edges().to_lower();
	for (const String &path : StudioPropBuilder::list_prop_files()) {
		const String name = path.get_file().get_basename();
		if (!query.is_empty() && !name.to_lower().contains(query)) {
			continue;
		}
		prop_list->add_item(path.get_extension().to_lower() == "glb" ? name + " [glb]" : name);
		prop_files.push_back(path);
	}
	if (prop_list->get_item_count() > 0) {
		prop_list->select(0);
	}
}

void StudioScene3DEditor::_open_prop_picker() {
	if (!scene_open) {
		return;
	}
	prop_search->clear();
	_refresh_props();
	prop_dialog->popup_centered(Size2(360, 420) * EDSCALE);
	prop_search->grab_focus();
}

void StudioScene3DEditor::_prop_picker_confirmed() {
	const PackedInt32Array picked = prop_list->get_selected_items();
	if (!picked.is_empty()) {
		_prop_list_activated(picked[0]);
	}
}

void StudioScene3DEditor::_prop_list_activated(int p_index) {
	if (p_index < 0 || p_index >= prop_files.size()) {
		return;
	}
	prop_dialog->hide();
	const String name = prop_files[p_index].get_file().get_basename();
	_add_object("prop_3d", name, name);
}

// The "+ Add" menu and the top of the right-click menu.
void StudioScene3DEditor::_fill_add_items(PopupMenu *p_menu) {
	p_menu->add_item(TTR("Add Prop..."), MENU_ADD_PROP);
	p_menu->add_item(TTR("Add Inline Prop"), MENU_ADD_INLINE_PROP);
	p_menu->add_item(TTR("Add Sprite (2D Cutout)"), MENU_ADD_SPRITE);
	p_menu->add_item(TTR("Add NPC"), MENU_ADD_NPC);
	p_menu->add_item(TTR("Add Player Spawn"), MENU_ADD_SPAWN);
	PopupMenu *lights = Object::cast_to<PopupMenu>(p_menu->get_node_or_null(NodePath("Lights")));
	if (!lights) {
		lights = memnew(PopupMenu);
		lights->set_name("Lights");
		lights->add_item(TTR("Directional Sun"), MENU_LIGHT_SUN);
		lights->add_item(TTR("Omni Point"), MENU_LIGHT_OMNI);
		lights->add_item(TTR("Spot"), MENU_LIGHT_SPOT);
		lights->connect("id_pressed", callable_mp(this, &StudioScene3DEditor::_menu_id_pressed));
		p_menu->add_child(lights);
	}
	p_menu->add_submenu_node_item(TTR("Add Light"), lights);
	p_menu->add_item(TTR("Add Trigger Volume"), MENU_ADD_TRIGGER);
	p_menu->add_item(TTR("Add Crowd Zone"), MENU_ADD_CROWD);
	p_menu->add_item(TTR("Add Camera Angle Marker"), MENU_ADD_MARKER);
}

void StudioScene3DEditor::_context_menu_requested(const Vector2 &p_position) {
	if (!scene_open) {
		return;
	}
	has_place_point = true;
	place_point = _ground_point_at(p_position);
	const bool has_items = !selection.is_empty() && !(selection.size() == 1 && sel_type == SEL_CAMERA);
	bool has_object = false;
	for (const Vector2i &entry : selection) {
		has_object = has_object || entry.x == SEL_OBJECT;
	}
	context_menu->clear(false); // Keep the Lights submenu node for reuse.
	_fill_add_items(context_menu);
	context_menu->add_separator();
	context_menu->add_item(TTR("Set Scene Camera from Current View"), MENU_CAMERA_FROM_VIEW);
	context_menu->set_item_disabled(context_menu->get_item_count() - 1, camera_mode);
	context_menu->add_separator();
	context_menu->add_item(TTR("Focus (F)"), MENU_FOCUS);
	context_menu->set_item_disabled(context_menu->get_item_count() - 1, selection.is_empty());
	context_menu->add_item(TTR("Snap to Floor (End)"), MENU_SNAP);
	context_menu->set_item_disabled(context_menu->get_item_count() - 1, !has_object);
	context_menu->add_item(TTR("Duplicate (Ctrl+D)"), MENU_DUPLICATE);
	context_menu->set_item_disabled(context_menu->get_item_count() - 1, !has_items);
	context_menu->add_item(TTR("Copy (Ctrl+C)"), MENU_COPY);
	context_menu->set_item_disabled(context_menu->get_item_count() - 1, !has_items);
	context_menu->add_item(TTR("Paste (Ctrl+V)"), MENU_PASTE);
	context_menu->set_item_disabled(context_menu->get_item_count() - 1, clipboard.is_empty());
	context_menu->add_item(TTR("Delete"), MENU_DELETE);
	context_menu->set_item_disabled(context_menu->get_item_count() - 1, !has_items);
	context_menu->set_position(viewport->get_screen_position() + p_position);
	context_menu->reset_size();
	context_menu->popup();
}

void StudioScene3DEditor::_menu_id_pressed(int p_id) {
	switch (p_id) {
		case MENU_ADD_PROP:
			_open_prop_picker(); // Keeps the place point until a prop is picked.
			return;
		case MENU_ADD_SPRITE:
			_add_object("sprite_2d");
			break;
		case MENU_ADD_NPC:
			_add_object("npc");
			break;
		case MENU_ADD_SPAWN:
			_add_object("player_spawn");
			break;
		case MENU_ADD_TRIGGER:
			_add_object("trigger_3d");
			break;
		case MENU_ADD_INLINE_PROP:
			_add_inline_prop();
			break;
		case MENU_ADD_CROWD:
			_add_object("crowd_zone_3d");
			break;
		case MENU_ADD_MARKER:
			_marker_from_view();
			break;
		case MENU_LIGHT_SUN:
			_add_light("directional");
			break;
		case MENU_LIGHT_OMNI:
			_add_light("omni");
			break;
		case MENU_LIGHT_SPOT:
			_add_light("spot");
			break;
		case MENU_CAMERA_FROM_VIEW:
			_camera_from_view();
			break;
		case MENU_FOCUS:
			_frame_selection();
			break;
		case MENU_SNAP:
			_snap_to_floor();
			break;
		case MENU_DUPLICATE:
			_duplicate_selected();
			break;
		case MENU_COPY:
			_copy_selected();
			break;
		case MENU_PASTE:
			_paste();
			break;
		case MENU_DELETE:
			_delete_selected();
			break;
		default:
			break;
	}
	has_place_point = false;
}

void StudioScene3DEditor::_fold_toggled(bool p_pressed, int p_section) {
	Button *button = p_section == 0 ? scene_fold_button : environment_fold_button;
	Control *frame = p_section == 0 ? scene_frame : environment_frame;
	frame->set_visible(p_pressed);
	button->set_text(String::utf8(p_pressed ? "▾ " : "▸ ") + (p_section == 0 ? TTR("Scene Settings") : TTR("Environment & Fog")));
}

Vector3 StudioScene3DEditor::_ground_point_at(const Point2 &p_pos) const {
	const Vector3 origin = viewport->get_ray_origin(p_pos);
	const Vector3 dir = viewport->get_ray_direction(p_pos);
	Vector3 hit;
	if (Plane(Vector3(0, 1, 0), 0).intersects_ray(origin, dir, &hit)) {
		return Vector3(Math::snapped(hit.x, _grid()), 0, Math::snapped(hit.z, _grid()));
	}
	return _placement_point();
}

Vector3 StudioScene3DEditor::_take_placement() {
	if (has_place_point) {
		has_place_point = false;
		return place_point;
	}
	return _placement_point();
}

void StudioScene3DEditor::_copy_selected() {
	Array copied;
	for (const Vector2i &entry : selection) {
		const Dictionary item = _item(SelectionType(entry.x), entry.y);
		if (item.is_empty() || entry.x == SEL_CAMERA) {
			continue;
		}
		Dictionary record;
		record["type"] = entry.x;
		record["item"] = item.duplicate(true);
		copied.push_back(record);
	}
	if (!copied.is_empty()) {
		clipboard = copied;
		_set_status(vformat(TTR("Copied %d item(s)."), copied.size()));
	}
}

void StudioScene3DEditor::_paste() {
	if (!scene_open || clipboard.is_empty()) {
		return;
	}
	_push_undo();
	Array objects = _array("objects");
	Array lights = _array("lights");
	Dictionary camera = _camera();
	Array markers = camera.get("markers", Array());
	bool has_spawn = false;
	for (int i = 0; i < objects.size(); i++) {
		has_spawn = has_spawn || String(Dictionary(objects[i]).get("kind", "")) == "player_spawn";
	}
	Vector<Vector2i> pasted;
	for (int c = 0; c < clipboard.size(); c++) {
		const Dictionary record = clipboard[c];
		const int type = record.get("type", SEL_NONE);
		Dictionary copy = Dictionary(record.get("item", Dictionary())).duplicate(true);
		if (copy.is_empty() || (type == SEL_OBJECT && String(copy.get("kind", "")) == "player_spawn" && has_spawn)) {
			continue; // One player spawn per scene.
		}
		set_vec3(copy, "position", get_vec3(copy, "position") + Vector3(0.5, 0, 0));
		copy["name"] = String(copy.get("name", "")) + " " + TTR("Copy");
		if (type == SEL_OBJECT) {
			copy["id"] = _unique_object_id();
			objects.push_back(copy);
			pasted.push_back(Vector2i(SEL_OBJECT, objects.size() - 1));
		} else if (type == SEL_LIGHT) {
			lights.push_back(copy);
			pasted.push_back(Vector2i(SEL_LIGHT, lights.size() - 1));
		} else if (type == SEL_MARKER) {
			copy["id"] = vformat("marker_%d", markers.size() + 1);
			markers.push_back(copy);
			pasted.push_back(Vector2i(SEL_MARKER, markers.size() - 1));
		}
	}
	scene["objects"] = objects;
	scene["lights"] = lights;
	camera["markers"] = markers;
	if (pasted.is_empty()) {
		_set_status(TTR("A scene has one player spawn."));
		return;
	}
	_rebuild_tree();
	_set_selection(pasted);
	_after_edit(true);
}

void StudioScene3DEditor::_duplicate_selected() {
	const Array previous = clipboard;
	clipboard = Array();
	_copy_selected();
	if (!clipboard.is_empty()) {
		_paste();
	}
	if (!previous.is_empty()) {
		clipboard = previous; // Duplicate doesn't replace what was copied.
	}
}

void StudioScene3DEditor::_delete_selected() {
	PackedInt32Array object_indices;
	PackedInt32Array light_indices;
	PackedInt32Array marker_indices;
	for (const Vector2i &entry : selection) {
		if (_item(SelectionType(entry.x), entry.y).is_empty()) {
			continue;
		}
		if (entry.x == SEL_OBJECT) {
			object_indices.push_back(entry.y);
		} else if (entry.x == SEL_LIGHT) {
			light_indices.push_back(entry.y);
		} else if (entry.x == SEL_MARKER) {
			marker_indices.push_back(entry.y);
		}
	}
	if (object_indices.is_empty() && light_indices.is_empty() && marker_indices.is_empty()) {
		return; // Nothing, or only the scene camera, which can't be deleted.
	}
	_push_undo();
	object_indices.sort();
	light_indices.sort();
	marker_indices.sort();
	Array objects = _array("objects");
	for (int i = object_indices.size() - 1; i >= 0; i--) {
		objects.remove_at(object_indices[i]);
	}
	Array lights = _array("lights");
	for (int i = light_indices.size() - 1; i >= 0; i--) {
		lights.remove_at(light_indices[i]);
	}
	Array markers = _camera().get("markers", Array());
	for (int i = marker_indices.size() - 1; i >= 0; i--) {
		markers.remove_at(marker_indices[i]);
	}
	selection.clear();
	selection.clear();
	sel_type = SEL_NONE;
	sel_index = -1;
	_after_edit(true);
	_update_selection_box();
}

// Drops each selected object onto the highest prop or trigger top directly beneath it (not counting other
// selected objects), else onto y = 0. Sprites and NPCs are anchored at their feet, so the same rule applies.
void StudioScene3DEditor::_snap_to_floor() {
	const Array objects = _array("objects");
	bool pushed = false;
	for (const Vector2i &entry : selection) {
		if (entry.x != SEL_OBJECT) {
			continue;
		}
		Dictionary item = _item(SEL_OBJECT, entry.y);
		if (item.is_empty()) {
			continue;
		}
		const AABB own = object_transform(item).xform(_object_bounds(item));
		real_t floor_y = 0.0;
		for (int i = 0; i < objects.size(); i++) {
			if (_is_selected(SEL_OBJECT, i)) {
				continue;
			}
			const Dictionary other = objects[i];
			const String kind = String(other.get("kind", ""));
			if (kind != "prop_3d" && kind != "trigger_3d") {
				continue;
			}
			const AABB other_box = object_transform(other).xform(_object_bounds(other));
			const real_t top = other_box.position.y + other_box.size.y;
			const bool overlaps = own.position.x < other_box.position.x + other_box.size.x && own.position.x + own.size.x > other_box.position.x && own.position.z < other_box.position.z + other_box.size.z && own.position.z + own.size.z > other_box.position.z;
			if (overlaps && top <= own.position.y + 0.0001 && top > floor_y) {
				floor_y = top;
			}
		}
		const real_t delta = floor_y - own.position.y;
		if (Math::abs(delta) < 0.0001) {
			continue;
		}
		if (!pushed) {
			_push_undo();
			pushed = true;
		}
		Vector3 position = get_vec3(item, "position");
		position.y += delta;
		set_vec3(item, "position", position);
	}
	if (pushed) {
		_after_edit(false);
	}
}

void StudioScene3DEditor::_frame_selection() {
	AABB box;
	bool any = false;
	for (const Vector2i &entry : selection) {
		const AABB item_box = _world_bounds(SelectionType(entry.x), entry.y);
		if (item_box.size == Vector3()) {
			continue;
		}
		if (any) {
			box.merge_with(item_box);
		} else {
			box = item_box;
			any = true;
		}
	}
	viewport->frame_aabb(any ? box : AABB(Vector3(-2, 0, -2), Vector3(4, 2, 4)));
}

// ---------------------------------------------------------------------------------------------
// Inspector.

void StudioScene3DEditor::_build_field(GridContainer *p_grid, int p_index) {
	const StudioScene3DFieldRow &spec = FIELD_ROWS[p_index];
	FieldWidget &field = field_widgets.write[p_index];
	field.label = memnew(Label);
	field.label->set_text(TTRGET(spec.label));
	p_grid->add_child(field.label);
	switch (spec.type) {
		case F_TEXT: {
			LineEdit *edit = memnew(LineEdit);
			edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioScene3DEditor::_field_text).bind(p_index));
			field.widgets[0] = edit;
			field.row = edit;
		} break;
		case F_PATH: {
			HBoxContainer *row = memnew(HBoxContainer);
			LineEdit *edit = memnew(LineEdit);
			edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
			edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioScene3DEditor::_field_text).bind(p_index));
			row->add_child(edit);
			Button *browse = memnew(Button);
			browse->set_text(TTRC("..."));
			browse->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEditor::_field_browse).bind(p_index));
			row->add_child(browse);
			field.widgets[0] = edit;
			field.row = row;
		} break;
		case F_CHOICE: {
			OptionButton *option = memnew(OptionButton);
			option->connect(SceneStringName(item_selected), callable_mp(this, &StudioScene3DEditor::_field_choice).bind(p_index));
			field.widgets[0] = option;
			field.row = option;
		} break;
		case F_EVENT: {
			// Milestone 3 QoL: the event ID, with a searchable picker of res://events.
			HBoxContainer *row = memnew(HBoxContainer);
			LineEdit *edit = memnew(LineEdit);
			edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
			edit->set_placeholder(TTRC("(no event)"));
			edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioScene3DEditor::_field_text).bind(p_index));
			row->add_child(edit);
			Button *pick = memnew(Button);
			pick->set_text(TTRC("Select Event..."));
			pick->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEditor::_field_pick_event).bind(p_index));
			row->add_child(pick);
			field.widgets[0] = edit;
			field.row = row;
		} break;
		case F_NUMBER:
		case F_INT: {
			SpinBox *spin = memnew(SpinBox);
			spin->set_min(spec.min);
			spin->set_max(spec.max);
			spin->set_step(spec.step);
			spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioScene3DEditor::_field_number).bind(p_index, -1));
			field.widgets[0] = spin;
			field.row = spin;
		} break;
		case F_BOOL: {
			CheckBox *check = memnew(CheckBox);
			check->connect(SceneStringName(toggled), callable_mp(this, &StudioScene3DEditor::_field_bool).bind(p_index));
			field.widgets[0] = check;
			field.row = check;
		} break;
		case F_COLOR: {
			ColorPickerButton *picker = memnew(ColorPickerButton);
			picker->set_custom_minimum_size(Size2(0, 24) * EDSCALE);
			picker->connect("color_changed", callable_mp(this, &StudioScene3DEditor::_field_color).bind(p_index));
			field.widgets[0] = picker;
			field.row = picker;
		} break;
		case F_OPTION: {
			OptionButton *option = memnew(OptionButton);
			const PackedStringArray entries = String(spec.options).split(",");
			for (const String &entry : entries) {
				option->add_item(entry.get_slicec(':', 1));
				field.option_values.push_back(entry.get_slicec(':', 0));
			}
			option->connect(SceneStringName(item_selected), callable_mp(this, &StudioScene3DEditor::_field_option).bind(p_index));
			field.widgets[0] = option;
			field.row = option;
		} break;
		case F_VEC3: {
			HBoxContainer *row = memnew(HBoxContainer);
			for (int axis = 0; axis < 3; axis++) {
				SpinBox *spin = memnew(SpinBox);
				spin->set_min(spec.min);
				spin->set_max(spec.max);
				spin->set_step(spec.step);
				spin->set_h_size_flags(Control::SIZE_EXPAND_FILL);
				spin->set_prefix(String::chr('X' + axis));
				spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioScene3DEditor::_field_number).bind(p_index, axis));
				row->add_child(spin);
				field.widgets[axis] = spin;
			}
			field.row = row;
		} break;
	}
	field.row->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	p_grid->add_child(field.row);
}

void StudioScene3DEditor::_fill_fields() {
	updating = true;
	const int cls = _selected_class();
	inspector->set_visible(scene_open);
	const String headings[] = { TTR("Prop"), TTR("Sprite"), TTR("NPC"), TTR("Player Spawn"), TTR("Trigger"), TTR("Sun"), TTR("Omni Light"), TTR("Spot Light"), TTR("Camera Angle Marker"), TTR("Scene Camera"), TTR("Crowd Zone") };
	if (cls < 0) {
		item_heading->set_text(TTR("Nothing selected"));
	} else if (selection.size() > 1) {
		item_heading->set_text(vformat(TTR("%d selected; editing %s (%s)"), selection.size(), String(_selected().get("name", headings[cls])), headings[cls]));
	} else {
		item_heading->set_text(headings[cls]);
	}
	for (int i = 0; i < FIELD_COUNT; i++) {
		const StudioScene3DFieldRow &spec = FIELD_ROWS[i];
		const FieldWidget &field = field_widgets[i];
		const bool is_item = spec.target == T_ITEM;
		const bool show = scene_open && (!is_item || (cls >= 0 && (spec.classes & CLS_BIT(cls))));
		field.label->set_visible(show);
		field.row->set_visible(show);
		if (!show) {
			continue;
		}
		const Dictionary info = _target_dict(Target(spec.target));
		const Variant value = info.get(spec.key, Variant());
		switch (spec.type) {
			case F_TEXT:
			case F_PATH:
			case F_EVENT: {
				// Milestone 3 QoL: never rewrite the field being typed in (set_text() puts the caret back at 0,
				// which typed text backwards), and leave unchanged text alone.
				LineEdit *edit = static_cast<LineEdit *>(field.widgets[0]);
				if (i != editing_field && edit->get_text() != String(value)) {
					edit->set_text(String(value));
				}
			} break;
			case F_NUMBER:
			case F_INT:
				static_cast<SpinBox *>(field.widgets[0])->set_value_no_signal(double(value));
				break;
			case F_BOOL:
				static_cast<CheckBox *>(field.widgets[0])->set_pressed_no_signal(bool(value));
				break;
			case F_COLOR:
				static_cast<ColorPickerButton *>(field.widgets[0])->set_pick_color(Color::html(String(value)));
				break;
			case F_OPTION: {
				const int at = field.option_values.find(String(value));
				static_cast<OptionButton *>(field.widgets[0])->select(MAX(at, 0));
			} break;
			case F_CHOICE: {
				const bool mood = String(spec.key) == "mood_preset";
				_fill_choice(i, mood ? String(Dictionary(scene.get("mood", Dictionary())).get("preset", "")) : String(info.get(spec.key, "")));
			} break;
			case F_VEC3: {
				const Vector3 v = get_vec3(info, spec.key, String(spec.key) == "scale" ? Vector3(1, 1, 1) : Vector3());
				for (int axis = 0; axis < 3; axis++) {
					static_cast<SpinBox *>(field.widgets[axis])->set_value_no_signal(v[axis]);
				}
			} break;
		}
	}
	_update_prop_tools();
	updating = false;
}

void StudioScene3DEditor::_write_field(int p_index, const Variant &p_value, int p_axis) {
	if (updating || !scene_open) {
		return;
	}
	const StudioScene3DFieldRow &spec = FIELD_ROWS[p_index];
	Dictionary info = _target_dict(Target(spec.target));
	if (info.is_empty()) {
		return;
	}
	_push_undo(vformat("field_%d_%d", p_index, p_axis));
	if (String(spec.key) == "mood_preset") {
		// The same "mood" a 2D area keeps: the preset's name and a copy of its effects.
		const String preset_id = p_value;
		const Dictionary preset = StudioDatabasePage::find_mood_preset(preset_id);
		if (preset_id.is_empty()) {
			info.erase("mood");
		} else {
			static const char *EFFECTS[] = { "vignette", "fog", "dust", "rain", "color_grade", "glow" };
			Dictionary mood;
			mood["preset"] = preset_id;
			for (const char *effect_name : EFFECTS) {
				const Dictionary in = preset.get(effect_name, Dictionary());
				Dictionary effect;
				effect["enabled"] = bool(in.get("enabled", false));
				effect["amount"] = CLAMP(double(in.get("amount", 0.0)), 0.0, 1.0);
				mood[effect_name] = effect;
			}
			info["mood"] = mood;
		}
	} else if (String(spec.key) == "condition_switch" && String(p_value).is_empty()) {
		info.erase("condition_switch");
		info.erase("condition_state");
	} else if (String(spec.key).begins_with("atmo_") && double(p_value) <= 0) {
		info.erase(spec.key);
	} else if (spec.type == F_VEC3) {
		Vector3 v = get_vec3(info, spec.key, String(spec.key) == "scale" ? Vector3(1, 1, 1) : Vector3());
		v[p_axis] = p_value;
		set_vec3(info, spec.key, v);
	} else if (spec.type == F_INT) {
		info[spec.key] = int(double(p_value));
	} else {
		info[spec.key] = p_value;
	}
	const String key = spec.key;
	editing_field = p_index; // _fill_fields() leaves this field's text (and caret) alone.
	static const char *DATA_ONLY_KEYS[] = { "title", "music", "name", "id", "event_id", "attach_to", "door_id", "target_door", "target_scene", "display_name", "passable", "pool", "density", "behavior", "locked", "locked_message", "transition_video", "condition_switch", "condition_state", "mood_preset", "atmo_blur", "atmo_heat", "atmo_grain" };
	bool data_only = false;
	for (const char *data_key : DATA_ONLY_KEYS) {
		data_only = data_only || key == data_key;
	}
	if (data_only) {
		// Text that doesn't change what the viewport shows: no world rebuild on every keystroke.
		_sync_start();
		_set_dirty(true);
		if (spec.target == T_ITEM && (key == "name" || key == "id")) {
			_rebuild_tree();
		}
		_fill_fields();
	} else {
		_after_edit(spec.target == T_ITEM && (key == "name" || key == "id"));
	}
	editing_field = -1;
}

void StudioScene3DEditor::_field_text(const String &p_text, int p_index) {
	_write_field(p_index, p_text, -1);
}

void StudioScene3DEditor::_field_number(double p_value, int p_index, int p_axis) {
	_write_field(p_index, p_value, p_axis);
}

void StudioScene3DEditor::_field_bool(bool p_pressed, int p_index) {
	_write_field(p_index, p_pressed, -1);
}

void StudioScene3DEditor::_field_color(const Color &p_color, int p_index) {
	_write_field(p_index, "#" + p_color.to_html(false), -1);
}

void StudioScene3DEditor::_field_option(int p_option, int p_index) {
	const FieldWidget &field = field_widgets[p_index];
	if (p_option >= 0 && p_option < field.option_values.size()) {
		_write_field(p_index, field.option_values[p_option], -1);
	}
}

void StudioScene3DEditor::_field_browse(int p_index) {
	path_field = p_index;
	const bool video = String(FIELD_ROWS[p_index].options) == "video";
	path_dialog->set_title(video ? TTR("Choose a Video") : TTR("Choose a Texture"));
	path_dialog->clear_filters();
	if (video) {
		path_dialog->add_filter("*.ogv", TTR("Ogg Theora Video"));
	} else {
		path_dialog->add_filter("*.png, *.jpg, *.jpeg, *.webp, *.svg", TTR("Images"));
	}
	path_dialog->popup_file_dialog();
}

void StudioScene3DEditor::_path_selected(const String &p_path) {
	if (path_field >= 0) {
		_write_field(path_field, p_path, -1);
	}
}

// ---------------------------------------------------------------------------------------------
// Phase 2: project dropdowns.

void StudioScene3DEditor::_load_choice_lists() {
	switch_ids = StudioDatabasePage::list_ids(StudioDatabasePage::REG_FLAGS);
	mood_ids = StudioDatabasePage::list_ids(StudioDatabasePage::REG_MOODS);
	pool_ids = StudioNpc::list_pools();
}

void StudioScene3DEditor::_fill_choice(int p_index, const String &p_current) {
	const String source = FIELD_ROWS[p_index].options;
	const PackedStringArray &ids = source == "switch" ? switch_ids : (source == "pool" ? pool_ids : mood_ids);
	OptionButton *option = static_cast<OptionButton *>(field_widgets[p_index].widgets[0]);
	option->clear();
	option->add_item(source == "switch" ? TTR("(always)") : TTR("(none)"));
	option->set_item_metadata(-1, String());
	for (const String &id : ids) {
		option->add_item(id);
		option->set_item_metadata(-1, id);
	}
	if (!p_current.is_empty() && !ids.has(p_current)) {
		option->add_item(vformat(TTR("%s (missing)"), p_current));
		option->set_item_metadata(-1, p_current);
	}
	for (int i = 0; i < option->get_item_count(); i++) {
		if (String(option->get_item_metadata(i)) == p_current) {
			option->select(i);
			break;
		}
	}
}

void StudioScene3DEditor::_field_choice(int p_option, int p_index) {
	OptionButton *option = static_cast<OptionButton *>(field_widgets[p_index].widgets[0]);
	if (p_option >= 0 && p_option < option->get_item_count()) {
		const String value = option->get_item_metadata(p_option);
		_write_field(p_index, value, -1);
	}
}

// ---------------------------------------------------------------------------------------------
// Phase 2: inline props.

void StudioScene3DEditor::_add_inline_prop() {
	if (!scene_open) {
		return;
	}
	const Vector3 at = _take_placement();
	_push_undo();
	Dictionary part = StudioPropBuilder::default_part("box", "Box");
	Array part_position;
	part_position.push_back(0.0);
	part_position.push_back(StudioPropBuilder::part_size(part).y * 0.5);
	part_position.push_back(0.0);
	part["position"] = part_position;
	Array parts;
	parts.push_back(part);
	Dictionary prop;
	prop["name"] = "Inline Prop";
	prop["pivot_preset"] = "bottom_center";
	prop["has_collision"] = true;
	prop["parts"] = parts;
	Dictionary object = default_object("prop_3d");
	object["id"] = _unique_object_id();
	object["name"] = "Inline Prop";
	object["prop"] = prop;
	set_vec3(object, "position", at);
	Array objects = _array("objects");
	objects.push_back(object);
	scene["objects"] = objects;
	_rebuild_tree();
	_select(SEL_OBJECT, objects.size() - 1);
	_after_edit(true);
	_set_status(TTR("Added an inline prop. Edit Parts... shapes it."));
}

int StudioScene3DEditor::_object_index(const String &p_object_id) const {
	const Array objects = _array("objects");
	for (int i = 0; i < objects.size(); i++) {
		if (String(Dictionary(objects[i]).get("id", "")) == p_object_id) {
			return i;
		}
	}
	return -1;
}

void StudioScene3DEditor::_update_prop_tools() {
	const bool show = scene_open && _selected_class() == CLS_PROP;
	prop_tools->set_visible(show);
	if (!show) {
		return;
	}
	const Dictionary object = _selected();
	const String prop_id = object.get("prop_id", "");
	const String path = prop_id.is_empty() ? String() : StudioPropBuilder::resolve_prop_id(prop_id);
	const bool json = path.get_extension().to_lower() == "json";
	edit_parts_button->set_disabled(!prop_id.is_empty() && !json); // A .glb has no parts.
	save_reusable_button->set_disabled(!has_inline_prop(object));
	open_maker_button->set_disabled(!json || !open_prop_callback.is_valid());
}

void StudioScene3DEditor::_edit_parts_pressed() {
	const Dictionary object = _selected();
	if (object.is_empty()) {
		return;
	}
	const String prop_id = object.get("prop_id", "");
	Dictionary prop;
	if (has_inline_prop(object)) {
		prop = object["prop"];
	} else if (!prop_id.is_empty()) {
		prop = StudioPropBuilder::read_prop(StudioPropBuilder::resolve_prop_id(prop_id));
		_set_status(vformat(TTR("Editing a copy of %s: Apply gives this object its own parts."), prop_id));
	}
	if (prop.is_empty()) {
		prop["name"] = String(object.get("name", "Inline Prop"));
		prop["parts"] = Array();
	}
	if (!inline_dialog) {
		inline_dialog = memnew(StudioInlinePropDialog);
		add_child(inline_dialog);
	}
	inline_object_id = object.get("id", "");
	inline_dialog->edit(prop, callable_mp(this, &StudioScene3DEditor::_inline_parts_applied));
}

void StudioScene3DEditor::_inline_parts_applied(const Dictionary &p_prop) {
	const int index = scene_open ? _object_index(inline_object_id) : -1;
	if (index < 0) {
		return;
	}
	_push_undo();
	Dictionary object = _item(SEL_OBJECT, index);
	object["prop"] = p_prop.duplicate(true);
	object["prop_id"] = "";
	bounds_cache.clear();
	_after_edit(false);
}

void StudioScene3DEditor::_save_reusable_pressed() {
	const Dictionary object = _selected();
	if (!has_inline_prop(object)) {
		return;
	}
	inline_object_id = object.get("id", "");
	reusable_id_edit->set_text(StudioPropBuilder::slugify(String(object.get("name", ""))));
	reusable_dialog->popup_centered(Size2(360, 0) * EDSCALE);
}

void StudioScene3DEditor::_save_reusable_confirmed() {
	const int index = scene_open ? _object_index(inline_object_id) : -1;
	if (index < 0) {
		return;
	}
	Dictionary object = _item(SEL_OBJECT, index);
	if (!has_inline_prop(object)) {
		return;
	}
	const String id = StudioPropBuilder::slugify(reusable_id_edit->get_text());
	if (id.is_empty()) {
		EditorNode::get_singleton()->show_warning(TTR("Give the prop an ID (a-z, 0-9 and _)."));
		return;
	}
	if (!StudioPropBuilder::resolve_prop_id(id).is_empty()) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("A prop with the ID %s already exists. Pick another ID."), id));
		return;
	}
	Dictionary prop = Dictionary(object["prop"]).duplicate(true);
	prop["id"] = id;
	prop = StudioPropBuilder::normalize(prop);
	const String path = StudioPropBuilder::path_for_id(id);
	const Error err = StudioPropBuilder::write_prop(path, prop);
	if (err != OK) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't write %s (error %d)."), path, err));
		return;
	}
	_push_undo();
	object["prop_id"] = id;
	object.erase("prop");
	bounds_cache.clear();
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->scan();
	}
	_after_edit(false);
	_set_status(vformat(TTR("Saved %s; this object now uses it."), path));
}

void StudioScene3DEditor::_open_maker_pressed() {
	const String prop_id = _selected().get("prop_id", "");
	const String path = prop_id.is_empty() ? String() : StudioPropBuilder::resolve_prop_id(prop_id);
	if (!path.is_empty() && open_prop_callback.is_valid()) {
		open_prop_callback.call(path);
	}
}

// ---------------------------------------------------------------------------------------------
// Milestone 3 QoL: the event picker and Center Camera on Player.

void StudioScene3DEditor::set_edit_event_callback(const Callable &p_callback) {
	event_picker->set_open_callback(p_callback);
}

void StudioScene3DEditor::_field_pick_event(int p_index) {
	event_field = p_index;
	const Dictionary info = _target_dict(Target(FIELD_ROWS[p_index].target));
	event_picker->open(String(info.get(FIELD_ROWS[p_index].key, "")), callable_mp(this, &StudioScene3DEditor::_event_picked));
}

void StudioScene3DEditor::_event_picked(const String &p_event_id) {
	if (event_field >= 0) {
		_write_field(event_field, p_event_id, -1);
		event_field = -1;
	}
}

// Keeps the scene camera's rotation, fov and distance, and slides it sideways so the middle of the Player
// Spawn (0.9 m above its feet) sits in the middle of its view.
void StudioScene3DEditor::_center_camera_on_player() {
	if (!scene_open) {
		return;
	}
	Vector3 spawn;
	bool found = false;
	const Array objects = _array("objects");
	for (int i = 0; i < objects.size() && !found; i++) {
		const Dictionary object = objects[i];
		if (String(object.get("kind", "")) == "player_spawn") {
			spawn = get_vec3(object, "position");
			found = true;
		}
	}
	if (!found) {
		_set_status(TTR("This scene has no Player Spawn to center on."));
		return;
	}
	Dictionary camera = scene["camera"];
	const Transform3D view = item_transform(camera);
	const Vector3 forward = -view.basis.get_column(2).normalized();
	const Vector3 focus = spawn + Vector3(0, 0.9, 0);
	// The point on the view's centre line nearest the spawn; moving the camera by the gap centres the spawn.
	const real_t along = MAX((focus - view.origin).dot(forward), real_t(0.01));
	const Vector3 centre = view.origin + forward * along;
	_push_undo();
	set_vec3(camera, "position", view.origin + (focus - centre));
	_after_edit(false);
	if (camera_mode) {
		_apply_camera_mode();
	}
	_set_status(TTR("Centered the scene camera on the Player Spawn."));
}

void StudioScene3DEditor::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_PROCESS: {
			if (is_visible_in_tree()) {
				gizmo.update();
				if (scene_open) {
					weather_fx.update(real_t(get_process_delta_time()), _weather_focus());
				}
			}
		} break;
		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (is_visible_in_tree()) {
				refresh();
			}
		} break;
	}
}

// ---------------------------------------------------------------------------------------------
// Construction.

static Button *_tool_button(const char *p_label, const char *p_tooltip) {
	Button *button = memnew(Button);
	button->set_text(TTRGET(p_label));
	if (p_tooltip) {
		button->set_tooltip_text(TTRGET(p_tooltip));
	}
	return button;
}

StudioScene3DEditor::StudioScene3DEditor() {
	field_widgets.resize(FIELD_COUNT);

	HSplitContainer *columns = StudioUI::make_columns();
	columns->set_v_size_flags(SIZE_EXPAND_FILL);

	// Left: the 3D scene browser on top, the scene hierarchy below.
	VSplitContainer *left = memnew(VSplitContainer);
	left->set_custom_minimum_size(Size2(220, 0) * EDSCALE);
	columns->add_child(StudioUI::frame(left));
	VBoxContainer *browser = memnew(VBoxContainer);
	browser->set_custom_minimum_size(Size2(0, 150) * EDSCALE);
	left->add_child(browser);
	list_heading = memnew(Label);
	list_heading->set_text(TTRC("3D Scenes"));
	browser->add_child(list_heading);
	scene_list = memnew(ItemList);
	scene_list->set_v_size_flags(SIZE_EXPAND_FILL);
	scene_list->connect(SceneStringName(item_selected), callable_mp(this, &StudioScene3DEditor::_scene_list_selected));
	browser->add_child(scene_list);
	HBoxContainer *scene_buttons = memnew(HBoxContainer);
	browser->add_child(scene_buttons);
	new_area_button = _tool_button(TTRC("New"), TTRC("Make a new 3D scene."));
	new_area_button->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEditor::_new_pressed));
	scene_buttons->add_child(new_area_button);
	convert_button = _tool_button(TTRC("Convert 2D..."), TTRC("Makes a new 3D scene from a 2D one. The 2D scene is left as it is."));
	convert_button->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEditor::_convert_pressed));
	scene_buttons->add_child(convert_button);
	delete_area_button = _tool_button(TTRC("Delete..."), TTRC("Move the selected 3D scene file to the system trash."));
	StudioUI::style_delete_button(delete_area_button);
	delete_area_button->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEditor::_delete_pressed));
	scene_buttons->add_child(delete_area_button);

	VBoxContainer *hierarchy = memnew(VBoxContainer);
	hierarchy->set_v_size_flags(SIZE_EXPAND_FILL);
	left->add_child(hierarchy);
	Label *hierarchy_heading = memnew(Label);
	hierarchy_heading->set_text(TTRC("Scene Hierarchy"));
	hierarchy->add_child(hierarchy_heading);
	item_tree = memnew(Tree);
	item_tree->set_hide_root(true);
	item_tree->set_select_mode(Tree::SELECT_MULTI);
	item_tree->set_v_size_flags(SIZE_EXPAND_FILL);
	item_tree->set_tooltip_text(TTRC("Ctrl+Click or Shift+Click selects several."));
	item_tree->connect("multi_selected", callable_mp(this, &StudioScene3DEditor::_tree_multi_selected));
	hierarchy->add_child(item_tree);

	// Center: one toolbar row, the viewport, the status line.
	VBoxContainer *center = memnew(VBoxContainer);
	center->set_h_size_flags(SIZE_EXPAND_FILL);
	columns->add_child(StudioUI::frame(center));
	HBoxContainer *toolbar = memnew(HBoxContainer);
	center->add_child(toolbar);

	Ref<ButtonGroup> view_group;
	view_group.instantiate();
	camera_mode_button = _tool_button(TTRC("Camera Mode"), TTRC("Render through the scene camera (or the selected Camera Angle Marker) at 16:9. Tab switches."));
	camera_mode_button->set_toggle_mode(true);
	camera_mode_button->set_button_group(view_group);
	camera_mode_button->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEditor::_set_camera_mode).bind(true));
	toolbar->add_child(camera_mode_button);
	free_roam_button = _tool_button(TTRC("Free Roam"), TTRC("Fly the editor camera: hold the right mouse button, then W A S D, Q / E and Shift. Tab switches."));
	free_roam_button->set_toggle_mode(true);
	free_roam_button->set_button_group(view_group);
	free_roam_button->set_pressed_no_signal(true);
	free_roam_button->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEditor::_set_camera_mode).bind(false));
	toolbar->add_child(free_roam_button);
	toolbar->add_child(memnew(VSeparator));

	add_menu_button = memnew(MenuButton);
	add_menu_button->set_text(TTRC("+ Add"));
	add_menu_button->set_flat(false);
	add_menu_button->set_tooltip_text(TTRC("Add an item at the middle of the view. Right-click the viewport to add it where you click."));
	_fill_add_items(add_menu_button->get_popup());
	add_menu_button->get_popup()->connect("id_pressed", callable_mp(this, &StudioScene3DEditor::_menu_id_pressed));
	add_menu_button->get_popup()->connect("about_to_popup", callable_mp(this, &StudioScene3DEditor::_take_placement)); // Clears a stale right-click point.
	toolbar->add_child(add_menu_button);
	toolbar->add_child(memnew(VSeparator));

	Ref<ButtonGroup> gizmo_group;
	gizmo_group.instantiate();
	// By StudioGizmo3D::Mode (Move, Scale, Rotate, Select); shown Select first.
	const char *mode_labels[4] = { TTRC("Move (M)"), TTRC("Scale (E)"), TTRC("Rotate (R)"), TTRC("Select (V)") };
	const int mode_order[4] = { StudioGizmo3D::MODE_SELECT, StudioGizmo3D::MODE_MOVE, StudioGizmo3D::MODE_SCALE, StudioGizmo3D::MODE_ROTATE };
	for (const int i : mode_order) {
		mode_buttons[i] = _tool_button(mode_labels[i], nullptr);
		mode_buttons[i]->set_toggle_mode(true);
		mode_buttons[i]->set_button_group(gizmo_group);
		mode_buttons[i]->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEditor::_set_gizmo_mode).bind(i));
		toolbar->add_child(mode_buttons[i]);
	}
	mode_buttons[StudioGizmo3D::MODE_MOVE]->set_pressed_no_signal(true);
	toolbar->add_child(memnew(VSeparator));

	grid_snap_option = memnew(OptionButton);
	for (const double snap : GRID_SNAP_VALUES) {
		grid_snap_option->add_item(String::num(snap));
	}
	grid_snap_option->select(1);
	grid_snap_option->set_tooltip_text(TTRC("Grid snap in metres."));
	toolbar->add_child(grid_snap_option);
	rotation_snap_option = memnew(OptionButton);
	for (const double snap : ANGLE_SNAP_VALUES) {
		rotation_snap_option->add_item(String::num(snap, 0) + String::utf8("°"));
	}
	rotation_snap_option->set_tooltip_text(TTRC("Rotation snap."));
	toolbar->add_child(rotation_snap_option);
	toolbar->add_child(memnew(VSeparator));

	Button *floor_button = _tool_button(TTRC("Snap to Floor"), TTRC("Drop the selected objects onto the surface beneath them (End)."));
	floor_button->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEditor::_snap_to_floor));
	toolbar->add_child(floor_button);
	toolbar->add_child(memnew(VSeparator));
	undo_button = _tool_button(TTRC("Undo"), TTRC("Ctrl+Z"));
	undo_button->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEditor::_undo));
	toolbar->add_child(undo_button);
	redo_button = _tool_button(TTRC("Redo"), TTRC("Ctrl+Y or Ctrl+Shift+Z"));
	redo_button->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEditor::_redo));
	toolbar->add_child(redo_button);
	toolbar->add_child(memnew(VSeparator));
	Button *save_button = _tool_button(TTRC("Save Scene"), TTRC("Also saved by Save All (Ctrl+S)."));
	save_button->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEditor::_save_pressed));
	toolbar->add_child(save_button);

	viewport_host = memnew(Control);
	viewport_host->set_v_size_flags(SIZE_EXPAND_FILL);
	viewport_host->set_h_size_flags(SIZE_EXPAND_FILL);
	viewport_host->set_custom_minimum_size(Size2(320, 240) * EDSCALE);
	viewport_host->connect("resized", callable_mp(this, &StudioScene3DEditor::_update_aspect));
	center->add_child(viewport_host);
	aspect = memnew(AspectRatioContainer);
	aspect->set_stretch_mode(AspectRatioContainer::STRETCH_FIT);
	viewport_host->add_child(aspect);
	aspect->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
	viewport = memnew(StudioPropViewport);
	viewport->set_default_sun_enabled(false); // Scenes bring their own lights.
	viewport->set_tooltip_text(TTRC("Click to select (Shift+click adds), drag on empty space to box-select. Hold the right button and use W A S D, Q / E and Shift to fly; right-click for the Add menu. F frames the selection."));
	viewport->connect(SceneStringName(gui_input), callable_mp(this, &StudioScene3DEditor::_viewport_input));
	viewport->set_context_menu_callback(callable_mp(this, &StudioScene3DEditor::_context_menu_requested));
	aspect->add_child(viewport);
	marquee_overlay = memnew(Control); // Same rect as the viewport (the aspect container fits both).
	marquee_overlay->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	marquee_overlay->connect("draw", callable_mp(this, &StudioScene3DEditor::_draw_marquee));
	aspect->add_child(marquee_overlay);
	selection_box = memnew(MeshInstance3D);
	selection_box->set_material_override(_selection_material());
	selection_box->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	viewport->get_overlay_root()->add_child(selection_box);
	gizmo.setup(viewport, this);

	status_label = memnew(Label);
	status_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	status_label->set_text(TTR("Pick a 3D scene on the left, or make a new one."));
	center->add_child(status_label);

	context_menu = memnew(PopupMenu);
	context_menu->connect("id_pressed", callable_mp(this, &StudioScene3DEditor::_menu_id_pressed));
	add_child(context_menu);

	// Right: the selected item first, then the collapsed Scene Settings and Environment & Fog.
	ScrollContainer *scroll = memnew(ScrollContainer);
	scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	PanelContainer *inspector_frame = StudioUI::frame(scroll);
	inspector_frame->set_custom_minimum_size(Size2(320, 0) * EDSCALE);
	columns->add_child(inspector_frame);
	VBoxContainer *inspector_box = memnew(VBoxContainer);
	inspector_box->set_h_size_flags(SIZE_EXPAND_FILL);
	scroll->add_child(inspector_box);
	inspector = inspector_box;

	item_heading = memnew(Label);
	inspector_box->add_child(item_heading);
	item_grid = memnew(GridContainer);
	item_grid->set_columns(2);
	inspector_box->add_child(StudioUI::frame(item_grid));

	// Phase 2: under a selected prop.
	VBoxContainer *tools = memnew(VBoxContainer);
	prop_tools = tools;
	inspector_box->add_child(tools);
	edit_parts_button = _tool_button(TTRC("Edit Parts..."), TTRC("Shape this object's own parts in the Prop Maker. On a referenced prop, Apply gives the object its own copy."));
	edit_parts_button->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEditor::_edit_parts_pressed));
	tools->add_child(edit_parts_button);
	save_reusable_button = _tool_button(TTRC("Save as Reusable Prop..."), TTRC("Write the parts to res://props/<id>.json and make this object use it."));
	save_reusable_button->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEditor::_save_reusable_pressed));
	tools->add_child(save_reusable_button);
	open_maker_button = _tool_button(TTRC("Edit in Prop Maker"), TTRC("Open this object's prop file on the Assets tab."));
	open_maker_button->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEditor::_open_maker_pressed));
	tools->add_child(open_maker_button);
	tools->hide();

	reusable_dialog = memnew(ConfirmationDialog);
	reusable_dialog->set_title(TTRC("Save as Reusable Prop"));
	reusable_dialog->set_ok_button_text(TTRC("Save"));
	reusable_id_edit = memnew(LineEdit);
	reusable_id_edit->set_placeholder(TTRC("Prop ID (a-z, 0-9, _)"));
	reusable_dialog->add_child(reusable_id_edit);
	reusable_dialog->register_text_enter(reusable_id_edit);
	reusable_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioScene3DEditor::_save_reusable_confirmed));
	add_child(reusable_dialog);

	scene_fold_button = memnew(Button);
	scene_fold_button->set_toggle_mode(true);
	scene_fold_button->set_flat(true);
	scene_fold_button->set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
	scene_fold_button->connect(SceneStringName(toggled), callable_mp(this, &StudioScene3DEditor::_fold_toggled).bind(0));
	inspector_box->add_child(scene_fold_button);
	scene_grid = memnew(GridContainer);
	scene_grid->set_columns(2);
	scene_frame = StudioUI::frame(scene_grid);
	inspector_box->add_child(scene_frame);

	environment_fold_button = memnew(Button);
	environment_fold_button->set_toggle_mode(true);
	environment_fold_button->set_flat(true);
	environment_fold_button->set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
	environment_fold_button->connect(SceneStringName(toggled), callable_mp(this, &StudioScene3DEditor::_fold_toggled).bind(1));
	inspector_box->add_child(environment_fold_button);
	environment_grid = memnew(GridContainer);
	environment_grid->set_columns(2);
	environment_frame = StudioUI::frame(environment_grid);
	inspector_box->add_child(environment_frame);

	for (int i = 0; i < FIELD_COUNT; i++) {
		const int target = FIELD_ROWS[i].target;
		_build_field(target == T_SCENE ? scene_grid : (target == T_ITEM ? item_grid : environment_grid), i);
	}
	// Milestone 3 QoL: frame the scene camera on the Player Spawn, keeping its rotation, fov and distance.
	scene_grid->add_child(memnew(Control));
	Button *center_button = _tool_button(TTRC("Center Camera on Player"), TTRC("Move the scene camera so the Player Spawn is in the middle of its view, keeping its rotation, FOV and viewing distance."));
	center_button->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEditor::_center_camera_on_player));
	scene_grid->add_child(center_button);
	event_picker = memnew(StudioEventPicker);
	add_child(event_picker);
	_fold_toggled(false, 0); // Collapsed by default.
	_fold_toggled(false, 1);

	add_child(columns);

	new_dialog = memnew(ConfirmationDialog);
	new_dialog->set_title(TTRC("New 3D Scene"));
	new_id_edit = memnew(LineEdit);
	new_id_edit->set_placeholder(TTRC("rm_ch01_scene_street"));
	new_dialog->add_child(new_id_edit);
	new_dialog->register_text_enter(new_id_edit);
	new_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioScene3DEditor::_new_confirmed));
	add_child(new_dialog);

	convert_dialog = memnew(ConfirmationDialog);
	convert_dialog->set_title(TTRC("Convert 2D Scene to 3D"));
	convert_option = memnew(OptionButton);
	convert_dialog->add_child(convert_option);
	convert_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioScene3DEditor::_convert_confirmed));
	add_child(convert_dialog);

	discard_dialog = memnew(ConfirmationDialog);
	discard_dialog->set_title(TTRC("Unsaved Changes"));
	discard_dialog->set_ok_button_text(TTRC("Discard"));
	StudioUI::style_delete_button(discard_dialog->get_ok_button());
	discard_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioScene3DEditor::_discard_confirmed));
	add_child(discard_dialog);

	delete_dialog = memnew(ConfirmationDialog);
	delete_dialog->set_title(TTRC("Delete 3D Scene"));
	delete_dialog->set_ok_button_text(TTRC("Delete"));
	StudioUI::style_delete_button(delete_dialog->get_ok_button());
	delete_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioScene3DEditor::_delete_confirmed));
	add_child(delete_dialog);

	path_dialog = memnew(EditorFileDialog);
	path_dialog->set_title(TTRC("Choose a Texture"));
	path_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_FILE);
	path_dialog->set_access(FileDialog::ACCESS_RESOURCES);
	path_dialog->add_filter("*.png, *.jpg, *.jpeg, *.webp, *.svg", TTRC("Images"));
	path_dialog->connect("file_selected", callable_mp(this, &StudioScene3DEditor::_path_selected));
	add_child(path_dialog);

	// Add Prop...: a searchable list of res://props (.json and .glb).
	prop_dialog = memnew(ConfirmationDialog);
	prop_dialog->set_title(TTRC("Add Prop"));
	prop_dialog->set_ok_button_text(TTRC("Place"));
	VBoxContainer *picker = memnew(VBoxContainer);
	prop_dialog->add_child(picker);
	prop_search = memnew(LineEdit);
	prop_search->set_placeholder(TTRC("Search props"));
	prop_search->set_clear_button_enabled(true);
	prop_search->connect(SceneStringName(text_changed), callable_mp(this, &StudioScene3DEditor::_refresh_props).unbind(1));
	picker->add_child(prop_search);
	prop_list = memnew(ItemList);
	prop_list->set_v_size_flags(SIZE_EXPAND_FILL);
	prop_list->set_custom_minimum_size(Size2(0, 280) * EDSCALE);
	prop_list->connect("item_activated", callable_mp(this, &StudioScene3DEditor::_prop_list_activated));
	picker->add_child(prop_list);
	prop_dialog->register_text_enter(prop_search);
	prop_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioScene3DEditor::_prop_picker_confirmed));
	add_child(prop_dialog);

	inspector->set_visible(false);
	_update_undo_buttons();
	set_process(true);
	set_process_shortcut_input(true);
}
