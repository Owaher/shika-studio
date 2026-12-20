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
#include "editor/plugins/studio_edit_timing.h"
#include "editor/plugins/studio_god_rays.h" // get_ray_tests().
#include "editor/plugins/studio_npc_generator.h" // StudioNpc::list_pools().
#include "editor/plugins/studio_editor_plugin.h" // StudioUI, StudioAreas.
#include "editor/plugins/studio_folder_tree.h"
#include "editor/plugins/studio_interchange.h"
#include "editor/plugins/studio_lighting_presets.h"
#include "editor/plugins/studio_prop_builder.h"
#include "editor/plugins/studio_prop_viewport.h"
#include "editor/plugins/studio_foliage.h"
#include "editor/plugins/studio_scene3d_env_panel.h"
#include "editor/plugins/studio_scene3d_foliage_panel.h"
#include "editor/plugins/studio_scene3d_terrain_panel.h"
#include "scene/3d/camera_3d.h"
#include "editor/plugins/studio_scene3d_builder.h"
#include "editor/plugins/studio_snap_choice.h"
#include "editor/settings/editor_settings.h"
#include "editor/plugins/studio_tiles_3d.h"
#include "editor/plugins/studio_walk_check.h"
#include "editor/plugins/studio_ui_fx.h"
#include "editor/plugins/studio_dock_window.h"
#include "editor/themes/editor_scale.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/light_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/reflection_probe.h"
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
#include "servers/rendering/rendering_server.h"

using namespace StudioScene3D;

static constexpr double GRID_SNAP_VALUES[] = { 0.05, 0.1, 0.25, 0.5, 1.0 }; // 1 m is the 3D map default.
static constexpr int GRID_SNAP_COUNT = sizeof(GRID_SNAP_VALUES) / sizeof(GRID_SNAP_VALUES[0]);
static constexpr double ANGLE_SNAP_VALUES[] = { 15.0, 45.0 };
static constexpr int ANGLE_SNAP_COUNT = sizeof(ANGLE_SNAP_VALUES) / sizeof(ANGLE_SNAP_VALUES[0]);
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
	CLS_TILE,
	CLS_MEDIA_SPRITE, // Only a field bit: a sprite_2d with media_type "sprite" (never returned by _selected_class).
	CLS_PROBE, // A reflection probe.
	CLS_DECAL,
	CLS_SCATTER,
	CLS_TERRAIN,
};
#define CLS_BIT(c) (1 << (c))
static constexpr int MASK_SPRITES = CLS_BIT(CLS_SPRITE) | CLS_BIT(CLS_NPC) | CLS_BIT(CLS_SPAWN);
static constexpr int MASK_OBJECTS = CLS_BIT(CLS_PROP) | MASK_SPRITES | CLS_BIT(CLS_TRIGGER) | CLS_BIT(CLS_CROWD) | CLS_BIT(CLS_TILE) | CLS_BIT(CLS_PROBE) | CLS_BIT(CLS_DECAL) | CLS_BIT(CLS_SCATTER) | CLS_BIT(CLS_TERRAIN);
static constexpr int MASK_CONDITION = CLS_BIT(CLS_NPC) | CLS_BIT(CLS_TRIGGER);
static constexpr int MASK_LIGHTS = CLS_BIT(CLS_LIGHT_DIR) | CLS_BIT(CLS_LIGHT_OMNI) | CLS_BIT(CLS_LIGHT_SPOT);
static constexpr int MASK_NAMED = MASK_OBJECTS | MASK_LIGHTS | CLS_BIT(CLS_MARKER);
static constexpr int MASK_TRANSFORM = MASK_NAMED | CLS_BIT(CLS_CAMERA);

// The inspector, one row per field. Scene, environment and fog fields always show; item fields show for
// the item classes in their mask. Target: 0 scene, 1 environment, 2 fog, 3 selected item, 4 the floor
// texture, 5 sky, 6 glow. Type: 0 text, 1 number, 2 integer, 3 check, 4 color, 5 option ("value:Label,..."), 6 vector,
// 7 file path ("video" in the options for .ogv), 8 event, 9 project dropdown ("switch", "pool" or
// "mood"), 10 two numbers.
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
	{ 0, "character_shadows", TTRC("Character Shadows"), 3, 0, 0, 0, "", 0 },
	{ 0, "weather_preset", TTRC("Weather"), 5, 0, 0, 0, "none:None,snow:Snow,rain:Rain,dust_motes:Dust Motes,leaves:Leaves,embers:Embers,ash:Ash,fireflies:Fireflies,wind_streaks:Wind Streaks", 0 },
	{ 0, "weather_intensity", TTRC("Weather Intensity"), 1, 0, 3, 0.05, "", 0 },
	{ 0, "camera_follow_player", TTRC("Camera Follows Player"), 3, 0, 0, 0, "", 0 },
	{ 0, "use_bounds", TTRC("Walk Bounds"), 3, 0, 0, 0, "", 0 },
	{ 0, "bounds_min", TTRC("Bounds Min"), 6, -10000, 10000, 0.1, "", 0 },
	{ 0, "bounds_max", TTRC("Bounds Max"), 6, -10000, 10000, 0.1, "", 0 },
	// Phase 6A: written only when changed, so older files gain no keys.
	{ 0, "ground_snap", TTRC("Ground Snap (NPCs)"), 3, 0, 0, 0, "", 0 },
	{ 0, "walk_slide", TTRC("Slide Along Walls"), 3, 0, 0, 0, "", 0 },
	{ 0, "camera_bounds_on", TTRC("Camera Bounds"), 3, 0, 0, 0, "", 0 },
	{ 0, "camera_bounds_min", TTRC("Camera Min (X, Z)"), 10, -10000, 10000, 0.1, "", 0 },
	{ 0, "camera_bounds_max", TTRC("Camera Max (X, Z)"), 10, -10000, 10000, 0.1, "", 0 },
	{ 0, "mood_preset", TTRC("Mood Preset"), 9, 0, 0, 0, "mood", 0 },
	{ 0, "atmo_blur", TTRC("Atmosphere Blur"), 1, 0, 1, 0.01, "", 0 },
	{ 0, "atmo_heat", TTRC("Heat Shimmer"), 1, 0, 1, 0.01, "", 0 },
	{ 0, "atmo_grain", TTRC("Film Grain"), 1, 0, 1, 0.01, "", 0 },
	{ 4, "enabled", TTRC("Floor Texture"), 3, 0, 0, 0, "", 0 },
	{ 4, "texture_path", TTRC("Floor Image"), 7, 0, 0, 0, "", 0 },
	{ 4, "tile_size", TTRC("Floor Tile Size (m)"), 10, 0.05, 500, 0.05, "", 0 },
	{ 4, "extent", TTRC("Floor Extent (m)"), 10, 1, 2000, 1, "", 0 },
	{ 1, "background_color", TTRC("Background"), 4, 0, 0, 0, "", 0 },
	{ 1, "ambient_color", TTRC("Ambient Color"), 4, 0, 0, 0, "", 0 },
	{ 1, "ambient_energy", TTRC("Ambient Energy"), 1, 0, 8, 0.05, "", 0 },
	{ 2, "enabled", TTRC("Fog"), 3, 0, 0, 0, "", 0 },
	{ 2, "mode", TTRC("Fog Mode"), 5, 0, 0, 0, "exponential:Exponential,linear:Linear", 0 },
	{ 2, "color", TTRC("Fog Color"), 4, 0, 0, 0, "", 0 },
	{ 2, "density", TTRC("Fog Density"), 1, 0, 1, 0.001, "", 0 },
	{ 2, "start", TTRC("Fog Start"), 1, 0, 500, 0.5, "", 0 },
	{ 2, "end", TTRC("Fog End"), 1, 0, 1000, 0.5, "", 0 },
	{ 5, "enabled", TTRC("Sky"), 3, 0, 0, 0, "", 0 },
	{ 5, "top_color", TTRC("Sky Top"), 4, 0, 0, 0, "", 0 },
	{ 5, "horizon_color", TTRC("Sky Horizon"), 4, 0, 0, 0, "", 0 },
	{ 5, "ground_color", TTRC("Sky Ground"), 4, 0, 0, 0, "", 0 },
	{ 5, "energy", TTRC("Sky Energy"), 1, 0, 16, 0.05, "", 0 },
	{ 6, "enabled", TTRC("Glow"), 3, 0, 0, 0, "", 0 },
	{ 6, "intensity", TTRC("Glow Intensity"), 1, 0, 8, 0.05, "", 0 },
	{ 6, "strength", TTRC("Glow Strength"), 1, 0, 2, 0.05, "", 0 },
	{ 6, "bloom", TTRC("Glow Bloom"), 1, 0, 1, 0.01, "", 0 },
	{ 6, "hdr_threshold", TTRC("Glow Threshold"), 1, 0, 4, 0.05, "", 0 },
	{ 1, "tonemap_mode", TTRC("Tonemap"), 5, 0, 0, 0, "linear:Linear,filmic:Filmic,aces:ACES,agx:AgX", 0 },
	{ 1, "tonemap_exposure", TTRC("Tonemap Exposure"), 1, 0.1, 4, 0.05, "", 0 },
	{ 1, "sky_radiance", TTRC("Sky Lights Ambient"), 3, 0, 0, 0, "", 0 },
	{ 7, "enabled", TTRC("SSAO"), 3, 0, 0, 0, "", 0 },
	{ 7, "radius", TTRC("SSAO Radius"), 1, 0.01, 16, 0.05, "", 0 },
	{ 7, "intensity", TTRC("SSAO Intensity"), 1, 0, 16, 0.05, "", 0 },
	{ 8, "enabled", TTRC("SSIL"), 3, 0, 0, 0, "", 0 },
	{ 8, "radius", TTRC("SSIL Radius"), 1, 0.01, 16, 0.05, "", 0 },
	{ 8, "intensity", TTRC("SSIL Intensity"), 1, 0, 16, 0.05, "", 0 },
	{ 3, "name", TTRC("Name"), 0, 0, 0, 0, "", MASK_NAMED },
	{ 3, "id", TTRC("ID"), 0, 0, 0, 0, "", CLS_BIT(CLS_MARKER) | MASK_LIGHTS },
	{ 3, "prop_id", TTRC("Prop ID"), 0, 0, 0, 0, "", CLS_BIT(CLS_PROP) },
	{ 3, "texture_path", TTRC("Texture"), 7, 0, 0, 0, "", MASK_SPRITES | CLS_BIT(CLS_TILE) },
	{ 3, "orientation", TTRC("Orientation"), 5, 0, 0, 0, "floor:Floor (flat),wall:Wall (upright)", CLS_BIT(CLS_TILE) },
	{ 3, "size", TTRC("Tile Size (m)"), 10, 0.01, 500, 0.01, "", CLS_BIT(CLS_TILE) },
	{ 3, "has_collision", TTRC("Collision"), 3, 0, 0, 0, "", CLS_BIT(CLS_TILE) },
	{ 3, "display_name", TTRC("Display Name"), 0, 0, 0, 0, "", MASK_CONDITION },
	{ 3, "character_id", TTRC("Character ID"), 0, 0, 0, 0, "", CLS_BIT(CLS_NPC) | CLS_BIT(CLS_SPAWN) },
	{ 3, "facing", TTRC("Facing"), 5, 0, 0, 0, "down:Down,up:Up,left:Left,right:Right", CLS_BIT(CLS_NPC) },
	{ 3, "passable", TTRC("Passable"), 3, 0, 0, 0, "", CLS_BIT(CLS_NPC) },
	{ 3, "pool", TTRC("NPC Pool"), 9, 0, 0, 0, "pool", CLS_BIT(CLS_CROWD) },
	{ 3, "density", TTRC("Density"), 2, 0, 20, 1, "", CLS_BIT(CLS_CROWD) },
	{ 3, "behavior", TTRC("Behavior"), 5, 0, 0, 0, "pass_through:Pass Through,stroll_pause:Stroll & Pause", CLS_BIT(CLS_CROWD) },
	{ 3, "interact_radius", TTRC("Interact Radius (m)"), 1, 0.1, 20, 0.1, "", CLS_BIT(CLS_NPC) },
	{ 3, "media_hframes", TTRC("Sheet Columns (hframes)"), 2, 1, 256, 1, "", CLS_BIT(CLS_MEDIA_SPRITE) },
	{ 3, "media_vframes", TTRC("Sheet Rows (vframes)"), 2, 1, 256, 1, "", CLS_BIT(CLS_MEDIA_SPRITE) },
	{ 3, "media_frames", TTRC("Frames (e.g. 0-3, 6)"), 0, 0, 0, 0, "", CLS_BIT(CLS_MEDIA_SPRITE) },
	{ 3, "media_fps", TTRC("Speed (FPS)"), 2, 1, 60, 1, "", CLS_BIT(CLS_MEDIA_SPRITE) },
	{ 3, "media_loop", TTRC("Loop"), 3, 0, 0, 0, "", CLS_BIT(CLS_MEDIA_SPRITE) },
	{ 3, "billboard_mode", TTRC("Billboard"), 5, 0, 0, 0, "disabled:Disabled,fixed_y:Fixed Y,enabled:Billboard", MASK_SPRITES },
	{ 3, "filter_nearest", TTRC("Nearest Filter"), 3, 0, 0, 0, "", MASK_SPRITES },
	{ 3, "mipmaps", TTRC("Mipmaps (Nearest)"), 3, 0, 0, 0, "", MASK_SPRITES },
	{ 3, "billboard_pivot", TTRC("Billboard Pivot"), 5, 0, 0, 0, "center:Center,feet:Feet", MASK_SPRITES },
	{ 3, "ground_offset_px", TTRC("Ground Offset (px, + sinks)"), 2, -512, 512, 1, "", MASK_SPRITES },
	{ 3, "shaded", TTRC("Shaded"), 3, 0, 0, 0, "", MASK_SPRITES },
	{ 3, "cast_shadow", TTRC("Cast Shadow"), 3, 0, 0, 0, "", MASK_SPRITES },
	{ 3, "double_sided", TTRC("Double Sided"), 3, 0, 0, 0, "", MASK_SPRITES },
	{ 3, "alpha_cut", TTRC("Alpha Cut"), 5, 0, 0, 0, "discard:Discard,opaque_prepass:Opaque Prepass,disabled:Disabled (Blend)", MASK_SPRITES },
	{ 3, "alpha_threshold", TTRC("Alpha Threshold"), 1, 0, 1, 0.01, "", MASK_SPRITES },
	{ 3, "render_priority", TTRC("Render Priority (blended)"), 2, -128, 127, 1, "", MASK_SPRITES },
	{ 3, "sorting_offset", TTRC("Sorting Offset (blended)"), 1, -1000, 1000, 0.1, "", MASK_SPRITES },
	{ 3, "highlight", TTRC("Outline"), 5, 0, 0, 0, "none:None,hover:Pointer Over,interact:In Reach,always:Always", MASK_SPRITES },
	{ 3, "highlight_color", TTRC("Outline Color"), 4, 0, 0, 0, "", MASK_SPRITES },
	{ 3, "trigger_type", TTRC("Trigger Type"), 5, 0, 0, 0, "event:Event,exit:Exit,area:Area", CLS_BIT(CLS_TRIGGER) },
	{ 3, "activation", TTRC("Activation"), 5, 0, 0, 0, "touch:Touch,action:Action Key,autorun:Autorun (On Enter)", CLS_BIT(CLS_TRIGGER) },
	{ 3, "once", TTRC("Once"), 3, 0, 0, 0, "", CLS_BIT(CLS_TRIGGER) | CLS_BIT(CLS_NPC) },
	{ 3, "event_id", TTRC("Event"), 8, 0, 0, 0, "", CLS_BIT(CLS_TRIGGER) | CLS_BIT(CLS_NPC) },
	{ 3, "target_scene", TTRC("Target Scene"), 0, 0, 0, 0, "", CLS_BIT(CLS_TRIGGER) },
	{ 3, "door_id", TTRC("Door ID"), 0, 0, 0, 0, "", CLS_BIT(CLS_TRIGGER) },
	{ 3, "target_door", TTRC("Target Door"), 0, 0, 0, 0, "", CLS_BIT(CLS_TRIGGER) },
	{ 3, "arrival_facing", TTRC("Arrival Facing (exits)"), 5, 0, 0, 0, ":Keep,down:Down,up:Up,left:Left,right:Right", CLS_BIT(CLS_TRIGGER) },
	{ 3, "facing", TTRC("Facing"), 5, 0, 0, 0, ":Keep,down:Down,up:Up,left:Left,right:Right", CLS_BIT(CLS_SPAWN) },
	{ 3, "ground_snap", TTRC("Ground Snap"), 5, 0, 0, 0, ":Area Setting,true:On,false:Off", CLS_BIT(CLS_NPC) | CLS_BIT(CLS_CROWD) },
	{ 3, "target_position", TTRC("Target Position"), 6, -1000, 1000, 0.01, "", CLS_BIT(CLS_TRIGGER) },
	{ 3, "attach_to", TTRC("Attach To (object ID)"), 0, 0, 0, 0, "", CLS_BIT(CLS_TRIGGER) },
	{ 3, "locked", TTRC("Locked (exits)"), 3, 0, 0, 0, "", CLS_BIT(CLS_TRIGGER) },
	{ 3, "locked_message", TTRC("Locked Message"), 0, 0, 0, 0, "", CLS_BIT(CLS_TRIGGER) },
	{ 3, "transition_video", TTRC("Transition Video"), 7, 0, 0, 0, "video", CLS_BIT(CLS_TRIGGER) },
	{ 3, "condition_switch", TTRC("Only When Switch"), 9, 0, 0, 0, "switch", MASK_CONDITION },
	{ 3, "condition_state", TTRC("Switch Is"), 5, 0, 0, 0, "on:On,off:Off", MASK_CONDITION },
	{ 3, "opacity", TTRC("Opacity"), 1, 0, 1, 0.05, "", CLS_BIT(CLS_PROP) | MASK_SPRITES | CLS_BIT(CLS_TILE) | CLS_BIT(CLS_CROWD) },
	// Physics overrides (see STUDIO_SPEC.md, "Physics props"): unset keys show and use the prop's values.
	{ 3, "physics_mode", TTRC("Physics"), 5, 0, 0, 0, ":Use Prop,static:Static,dynamic:Dynamic,pushable:Pushable", CLS_BIT(CLS_PROP) },
	{ 3, "mass", TTRC("Mass (kg)"), 1, 0.01, 10000, 0.01, "", CLS_BIT(CLS_PROP) },
	{ 3, "friction", TTRC("Friction"), 1, 0, 1, 0.01, "", CLS_BIT(CLS_PROP) },
	{ 3, "bounce", TTRC("Bounce"), 1, 0, 1, 0.01, "", CLS_BIT(CLS_PROP) },
	{ 3, "gravity_scale", TTRC("Gravity Scale"), 1, -10, 10, 0.05, "", CLS_BIT(CLS_PROP) },
	{ 3, "push_impulse", TTRC("Push Impulse"), 1, 0, 100, 0.1, "", CLS_BIT(CLS_PROP) },
	{ 3, "position", TTRC("Position"), 6, -1000, 1000, 0.01, "", MASK_TRANSFORM },
	{ 3, "rotation_deg", TTRC("Rotation"), 6, -360, 360, 0.1, "", MASK_TRANSFORM & ~CLS_BIT(CLS_TERRAIN) },
	{ 3, "scale", TTRC("Scale"), 6, 0.01, 100, 0.01, "", CLS_BIT(CLS_PROP) | MASK_SPRITES | CLS_BIT(CLS_TILE) },
	{ 3, "size", TTRC("Size (m)"), 6, 0.05, 500, 0.01, "", CLS_BIT(CLS_TRIGGER) | CLS_BIT(CLS_CROWD) | CLS_BIT(CLS_PROBE) | CLS_BIT(CLS_DECAL) | CLS_BIT(CLS_SCATTER) },
	{ 3, "color", TTRC("Light Color"), 4, 0, 0, 0, "", MASK_LIGHTS },
	{ 3, "energy", TTRC("Energy"), 1, 0, 16, 0.05, "", MASK_LIGHTS },
	{ 3, "range", TTRC("Range"), 1, 0.1, 200, 0.1, "", CLS_BIT(CLS_LIGHT_OMNI) | CLS_BIT(CLS_LIGHT_SPOT) },
	{ 3, "spot_angle", TTRC("Spot Angle"), 1, 1, 89, 0.5, "", CLS_BIT(CLS_LIGHT_SPOT) },
	{ 3, "shadow_enabled", TTRC("Shadows"), 3, 0, 0, 0, "", MASK_LIGHTS },
	{ 3, "shadow_blur", TTRC("Shadow Blur"), 1, 0, 10, 0.1, "", MASK_LIGHTS },
	{ 3, "god_ray", TTRC("God Ray"), 3, 0, 0, 0, "", CLS_BIT(CLS_LIGHT_SPOT) | CLS_BIT(CLS_LIGHT_OMNI) },
	{ 3, "ray_opacity", TTRC("Ray Opacity"), 1, 0, 1, 0.01, "", CLS_BIT(CLS_LIGHT_SPOT) | CLS_BIT(CLS_LIGHT_OMNI) },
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
	if (kind == "tile_3d") {
		return CLS_TILE;
	}
	if (kind == "reflection_probe") {
		return CLS_PROBE;
	}
	if (kind == "scatter_3d") {
		return CLS_SCATTER;
	}
	if (kind == "terrain_3d") {
		return CLS_TERRAIN;
	}
	if (kind == "decal_3d") {
		return CLS_DECAL;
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
		case T_SKY:
			return Dictionary(scene.get("environment", Dictionary())).get("sky", Dictionary());
		case T_GLOW:
			return Dictionary(scene.get("environment", Dictionary())).get("glow", Dictionary());
		case T_SSAO:
			return Dictionary(scene.get("environment", Dictionary())).get("ssao", Dictionary());
		case T_SSIL:
			return Dictionary(scene.get("environment", Dictionary())).get("ssil", Dictionary());
		case T_FLOOR:
			return scene.has("floor_texture") ? Dictionary(scene["floor_texture"]) : StudioTiles::default_floor_texture();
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
	return grid_snap->get_value();
}

real_t StudioScene3DEditor::_angle_snap() const {
	return rotation_snap->get_value();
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
	Vector3 point;
	return _surface_point(viewport->get_size() * 0.5, point) ? point : Vector3();
}

// ---------------------------------------------------------------------------------------------
// Undo.

void StudioScene3DEditor::_push_undo(const String &p_key) {
	drag_undo_pending = false; // Another edit mid-press: its step covers the drag too.
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	if (!p_key.is_empty() && p_key == last_undo_key && now - last_undo_ticks < UNDO_COALESCE_MSEC_3D) {
		last_undo_ticks = now;
		return;
	}
	last_undo_key = p_key;
	last_undo_ticks = now;
	_push_snapshot(scene.duplicate(true));
}

void StudioScene3DEditor::_push_snapshot(const Dictionary &p_scene) {
	undo_stack.push_back(p_scene);
	if (undo_stack.size() > UNDO_LIMIT_3D) {
		undo_stack.remove_at(0);
	}
	redo_stack.clear();
	_update_undo_buttons();
}

void StudioScene3DEditor::_restore(const Dictionary &p_scene) {
	terrain_panel->cancel_stroke();
	scene = p_scene;
	if (drag_undo_pending) {
		drag_undo_snapshot = scene.duplicate(true);
	}
	last_undo_key = String();
	_set_dirty(true);
	_validate_selection();
	_rebuild_tree();
	_fill_fields();
	if (!_try_update_changed()) {
		_rebuild_world();
	}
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

void StudioScene3DEditor::refresh() {
	_refresh_scene_list();
	bounds_cache.clear();
	_load_choice_lists();
	tile_palette->refresh();
	if (scene_open) {
		_fill_fields();
		_rebuild_world(); // A prop or character edited on another tab shows its new look.
	}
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
	const bool is_light = reveal_kind == "light";
	const Array items = is_marker ? Array(_camera().get("markers", Array())) : _array(is_light ? "lights" : "objects");
	for (int i = 0; i < items.size(); i++) {
		if (items[i].get_type() == Variant::DICTIONARY && String(Dictionary(items[i]).get("id", "")) == reveal_id) {
			_select(is_marker ? SEL_MARKER : (is_light ? SEL_LIGHT : SEL_OBJECT), i);
			_frame_selection();
			return;
		}
	}
	_set_status(vformat(TTR("%s has no %s with the ID %s."), loaded_path.get_file(), is_marker ? TTR("Camera Angle Marker") : TTR("object"), reveal_id));
}

void StudioScene3DEditor::set_area_folder(const String &p_folder, const String &p_kind) {
	area_folder = p_folder;
	area_kind = p_kind;
	dock_canvas->set_page_id(p_kind == "map" ? "maps" : "side_scroll");
	const bool is_map = area_kind == "map";
	list_heading->set_text(is_map ? TTR("Maps") : TTR("Scenes"));
	new_area_button->set_tooltip_text(is_map ? TTR("Make a new 3D map (free movement, a high camera, a 1 m grid).") : TTR("Make a new 3D scene."));
	convert_button->set_visible(!is_map); // Converting works on 2D scenes, not tile maps.
	new_dialog->set_title(is_map ? TTR("New 3D Map") : TTR("New 3D Scene"));
	new_id_edit->set_placeholder(is_map ? String("rm_ch01_map_town") : String("rm_ch01_scene_street"));
	area_tree->set_list_key(is_map ? "maps" : "story"); // The browser folders in studio_folders.json.
	area_actions->setup(is_map ? TTR("map") : TTR("scene"), callable_mp(this, &StudioScene3DEditor::_is_area_unsaved), callable_mp(this, &StudioScene3DEditor::_area_action_done));
	grid_snap->load(is_map ? "map_grid" : "scene_grid", is_map ? GRID_SNAP_COUNT - 1 : 1);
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
		_select_loaded_area(); // Keep showing the open file until the user decides.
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
		EditorNode::get_singleton()->show_warning(vformat(TTR("%s isn't a 3D file. 2D files from earlier versions still play, but have no editor."), p_path));
		_refresh_scene_list();
		return;
	}
	scene = normalize(info);
	loaded_path = p_path;
	disk_md5 = FileAccess::get_md5(p_path);
	scene_open = true;
	camera_target_id = String();
	undo_stack.clear();
	redo_stack.clear();
	last_undo_key = String();
	selection.clear();
	sel_type = SEL_NONE;
	sel_index = -1;
	selected_folder = String();
	stroke_active = false;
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
	disk_md5 = String();
	camera_target_id = String();
	selection.clear();
	sel_type = SEL_NONE;
	sel_index = -1;
	selected_folder = String();
	stroke_active = false;
	inspector->set_visible(false);
	weather_fx.detach();
	viewport->set_prop(nullptr);
	viewport->get_camera()->set_attributes(Ref<CameraAttributes>());
	environment_panel->show_target(Dictionary());
	item_panel->show_target(Dictionary());
	wind_panel->show_target(Dictionary());
	scatter_panel->show_target(Dictionary());
	terrain_panel->cancel_stroke();
	terrain_panel->show_target(Dictionary());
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
	if (path == loaded_path && _changed_on_disk(path)) {
		_show_conflict();
		return false;
	}
	StudioInterchange::stamp_requires(scene);
	StudioInterchange::stamp_requires(scene);
	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE, &err);
	if (file.is_null() || !file->store_string(JSON::stringify(scene, "\t", false) + "\n")) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't write %s."), path));
		return false;
	}
	file.unref();
	loaded_path = path;
	disk_md5 = FileAccess::get_md5(path); // Our own write is not an outside change.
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
	scene["created"] = StudioFolders::now(); // For the Most Recent sort.
	selected_folder = String();
	camera_target_id = String();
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
	camera_target_id = String();
	scene["created"] = StudioFolders::now();
	selected_folder = String();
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

// ---------------------------------------------------------------------------------------------
// World and selection.

// The box a click tests. A billboard turns to the camera, so its thin box is given the depth it can turn through
// (walk limits keep using the object's own bounds).
AABB StudioScene3DEditor::_pick_bounds(const Dictionary &p_object) const {
	AABB bounds = _object_bounds(p_object);
	const String kind = p_object.get("kind", "");
	const String billboard = p_object.get("billboard_mode", "fixed_y");
	if ((kind == "sprite_2d" || kind == "npc" || kind == "player_spawn") && billboard != "disabled") {
		const real_t half = billboard == "enabled" ? MAX(bounds.size.x, bounds.size.y) * 0.5 : bounds.size.x * 0.5;
		bounds.position.z = -half;
		bounds.size.z = half * 2;
		bounds.position.x = -half;
		bounds.size.x = half * 2;
	}
	return bounds;
}

AABB StudioScene3DEditor::_object_bounds(const Dictionary &p_object) const {
	// Uncached for terrain: its box follows its heights.
	if (is_box_kind(String(p_object.get("kind", ""))) || String(p_object.get("kind", "")) == "terrain_3d") {
		return object_local_bounds(p_object);
	}
	if (bounds_generation != StudioPropBuilder::get_cache_generation()) {
		bounds_generation = StudioPropBuilder::get_cache_generation();
		bounds_cache.clear(); // A prop changed on disk.
	}
	const String key = vformat("%s|%s|%s|%s|%s|%s|%d", String(p_object.get("kind", "")), String(p_object.get("prop_id", "")), String(p_object.get("texture_path", "")), vformat("%s/%s/%s", String(p_object.get("pixel_size", "")), String(p_object.get("media_hframes", "")), vformat("%s/%s", String(p_object.get("media_vframes", "")), String(p_object.get("ground_offset_px", "")))), String(p_object.get("character_id", "")), uses_rpg_sheet(scene) ? "rpg" : "side", int64_t(p_object.get("prop", Variant()).hash()));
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

void StudioScene3DEditor::_panel_changed() {
	_set_dirty(true);
	_rebuild_world();
	_fill_fields();
}

void StudioScene3DEditor::_after_edit(bool p_rebuild_tree) {
	_sync_start();
	_set_dirty(true);
	if (p_rebuild_tree) {
		_rebuild_tree();
	}
	_fill_fields();
	if (!_try_update_changed()) {
		_rebuild_world();
	}
}

void StudioScene3DEditor::_after_lock_edit() {
	const StudioEditTiming::Scope timer("_after_lock_edit");
	_set_dirty(true);
	_rebuild_tree();
	_fill_fields();
	_update_selection_box();
}

void StudioScene3DEditor::_rebuild_world(const char *p_caller) {
	if (!scene_open) {
		return;
	}
	const bool timing = StudioEditTiming::enabled();
	StudioEditTiming::Stages stages;
	uint64_t ray_tests = 0;
	if (timing) {
		stages.start();
		ray_tests = StudioGodRays::get_ray_tests();
	}
	const auto mark = [&](const char *p_stage) {
		if (timing) {
			stages.mark(p_stage);
		}
	};
	BuildOptions options;
	options.editor = true;
	options.show_camera = true; // _apply_outline_visibility() hides it in Camera Mode.
	options.timing = timing ? &stages : nullptr;
	weather_fx.detach(); // The emitters go with the old world.
	mark("weather_off");
	Node3D *world = build(scene, options);
	built_scene = scene.duplicate(true);
	built_generation = StudioPropBuilder::get_cache_generation();
	if (!preview_wind) {
		StudioFoliage::apply_wind(world, StudioFoliage::effective_wind(Variant())); // Held still.
		mark("wind_hold");
	}
	viewport->set_prop(world);
	mark("set_world");
	viewport->set_environment_override(make_environment(scene));
	mark("env_override");
	walk_overlay_world = world->get_instance_id();
	_refresh_walk_overlay();
	mark("walk_view");
	_apply_outline_visibility();
	mark("outlines");
	_update_selection_box();
	mark("selection_box");
	_apply_camera_mode();
	mark("camera");
	// The scene's starting weather, live in the viewport.
	weather_fx.attach(world);
	weather_fx.update(0, _weather_focus());
	weather_fx.set_weather(StudioWeather3D::scene_default(scene), 0);
	mark("weather");
	if (timing) {
		print_line(vformat("[shika-timing] rebuild caller=%s total=%.1f ms |%s | objects=%d solids=%d ray_tests=%d", p_caller, stages.total_ms(), stages.report, stages.objects, stages.solids, int64_t(StudioGodRays::get_ray_tests() - ray_tests)));
		timing_frame_caller = p_caller;
		timing_frame_start = StudioEditTiming::now();
		timing_frames_left = 2;
		if (timing_drawn.is_null()) {
			timing_drawn = callable_mp(this, &StudioScene3DEditor::_timing_frame_drawn);
		}
		if (!RenderingServer::get_singleton()->is_connected(SNAME("frame_post_draw"), timing_drawn)) {
			RenderingServer::get_singleton()->connect(SNAME("frame_post_draw"), timing_drawn);
		}
		queue_redraw();
	}
}

// Includes freeing the old world, the GPU's work on the new one and any wait between frames.
void StudioScene3DEditor::_timing_frame_drawn() {
	if (--timing_frames_left > 0) {
		queue_redraw(); // An idle editor wouldn't draw a second frame.
		return;
	}
	print_line(vformat("[shika-timing] rebuild caller=%s second_frame=+%.1f ms after it returned", timing_frame_caller, StudioEditTiming::ms_since(timing_frame_start)));
	if (timing_drawn.is_valid() && RenderingServer::get_singleton()->is_connected(SNAME("frame_post_draw"), timing_drawn)) {
		RenderingServer::get_singleton()->disconnect(SNAME("frame_post_draw"), timing_drawn);
	}
}

// The optional walk view (everything off until ticked), replaced whole.
void StudioScene3DEditor::_refresh_walk_overlay() {
	Node3D *world = Object::cast_to<Node3D>(ObjectDB::get_instance(walk_overlay_world));
	if (!world) {
		return;
	}
	Node *old = world->get_node_or_null(NodePath("StudioWalkOverlay"));
	if (old) {
		world->remove_child(old);
		memdelete(old);
	}
	if (walk_overlay_flags && scene_open) {
		world->add_child(StudioWalkCheck::build_overlay(scene, walk_overlay_flags));
	}
}

void StudioScene3DEditor::_walk_view_toggled(int p_flag) {
	walk_overlay_flags ^= p_flag;
	PopupMenu *popup = walk_view_button->get_popup();
	popup->set_item_checked(popup->get_item_index(p_flag), (walk_overlay_flags & p_flag) != 0);
	_refresh_walk_overlay();
}

// The walkable surface (or the floor) under a point of the view, snapped to the grid on X / Z.
bool StudioScene3DEditor::_surface_point(const Point2 &p_pos, Vector3 &r_point) const {
	const real_t floor_y = double(scene.get("floor_height", 0.0));
	Vector<WalkSolid> solids;
	collect_walk_solids(scene, solids);
	Vector3 hit;
	if (!StudioWalkCheck::raycast(solids, viewport->get_ray_origin(p_pos), viewport->get_ray_direction(p_pos), floor_y, hit)) {
		return false;
	}
	r_point = Vector3(Math::snapped(hit.x, _grid()), hit.y, Math::snapped(hit.z, _grid()));
	// Snapping can move off the surface that was clicked: stand on what is there.
	const WalkProbe probe = probe_walk(solids, r_point, floor_y);
	r_point.y = probe.has_ground ? probe.ground : floor_y;
	return true;
}

void StudioScene3DEditor::_set_preview_wind(bool p_on) {
	preview_wind = p_on;
	_apply_world_wind();
}

void StudioScene3DEditor::_apply_world_wind() {
	const StudioEditTiming::Scope timer("_apply_world_wind");
	if (scene_open && viewport->get_prop()) {
		const Variant environment = preview_wind ? scene.get("environment", Variant()) : Variant();
		StudioFoliage::apply_wind(viewport->get_prop(), StudioFoliage::effective_wind(environment));
	}
	_update_selection_box();
}

void StudioScene3DEditor::_wind_changed() {
	_set_dirty(true);
	_apply_world_wind();
	_fill_fields();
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

static void _set_helpers_visible(Node *p_node, bool p_visible) {
	if (Node3D *node = Object::cast_to<Node3D>(p_node)) {
		if (node->has_meta(SNAME("studio_helper"))) {
			node->set_visible(p_visible);
			return; // Its children are only lines.
		}
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		_set_helpers_visible(p_node->get_child(i), p_visible);
	}
}

// Every editor helper outline is on only while the toggle is on and the viewport isn't fullscreen.
void StudioScene3DEditor::_apply_outline_visibility() {
	const bool show = outlines_enabled && !viewport_fullscreen;
	if (selection_box) {
		selection_box->set_visible(show);
	}
	if (viewport) {
		viewport->set_grid_visible(show); // The floor grid and its axis lines.
	}
	if (viewport && viewport->get_prop()) {
		_set_helpers_visible(viewport->get_prop(), show);
		if (camera_mode) { // The view is the scene camera's own: its frustum stays built, but hidden.
			Node *world = viewport->get_prop();
			for (int i = 0; i < world->get_child_count(); i++) {
				Node3D *child = Object::cast_to<Node3D>(world->get_child(i));
				if (child && String(child->get_meta(SNAME("studio_drag_key"), String())) == "camera") {
					child->set_visible(false);
				}
			}
		}
	}
}

void StudioScene3DEditor::_set_outlines_enabled(bool p_enabled) {
	outlines_enabled = p_enabled;
	_apply_outline_visibility();
	_set_status(outlines_enabled ? TTR("Outlines on (` toggles).") : TTR("Outlines off (` toggles)."));
}

// 3D Viewport Fullscreen: the viewport's dock window fills the Studio canvas. The user's own maximized state
// and Outlines choice come back when it ends.
void StudioScene3DEditor::_set_viewport_fullscreen(bool p_fullscreen) {
	if (viewport_fullscreen == p_fullscreen) {
		return;
	}
	viewport_fullscreen = p_fullscreen;
	if (viewport_window) {
		if (p_fullscreen) {
			fullscreen_was_maximized = viewport_window->is_maximized();
			viewport_window->set_maximized(true);
		} else {
			viewport_window->set_maximized(fullscreen_was_maximized);
		}
	}
	_apply_outline_visibility();
}

// Outlines every selected item (the primary one brighter), in world space.
void StudioScene3DEditor::_update_selection_box() {
	const StudioEditTiming::Scope timer("_update_selection_box", !drag_active);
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

void StudioScene3DEditor::_track_camera_target() {
	if (sel_type == SEL_CAMERA) {
		camera_target_id = String();
	} else if (sel_type == SEL_MARKER) {
		const Dictionary marker = _item(SEL_MARKER, sel_index);
		if (!marker.is_empty()) {
			camera_target_id = marker.get("id", String());
		}
	}
}

Dictionary StudioScene3DEditor::_active_camera() const {
	const Dictionary marker = find_marker(scene, camera_target_id);
	return marker.is_empty() ? Dictionary(_camera()) : marker; // A deleted marker falls back.
}

void StudioScene3DEditor::_apply_camera_mode() {
	_track_camera_target(); // A selected marker may have been renamed or restored by undo.
	if (!camera_mode) {
		viewport->clear_camera_override();
		viewport->get_camera()->set_attributes(Ref<CameraAttributes>()); // Free Roam is never blurred.
		return;
	}
	const Dictionary item = _active_camera();
	viewport->set_camera_override(item_transform(item), double(item.get("fov", 30.0)));
	viewport->get_camera()->set_attributes(make_camera_attributes(scene));
}

void StudioScene3DEditor::_set_camera_mode(bool p_camera_mode) {
	camera_mode = p_camera_mode;
	camera_mode_button->set_pressed_no_signal(camera_mode);
	free_roam_button->set_pressed_no_signal(!camera_mode);
	_update_aspect();
	{
		// Only what the two modes show differently: no world rebuild.
		const StudioEditTiming::Scope timer("_set_camera_mode");
		_apply_outline_visibility();
		if (scene_open) {
			_apply_camera_mode();
		}
		_update_selection_box();
	}
	_set_status(camera_mode ? TTR("Camera Mode: rendering through the last selected camera or Camera Angle Marker.") : TTR("Free Roam Mode: hold the right mouse button and use W A S D, Q / E and Shift to fly."));
}

void StudioScene3DEditor::_update_aspect() {
	const Size2 size = viewport_host->get_size();
	aspect->set_ratio(camera_mode ? 16.0 / 9.0 : MAX(size.x / MAX(size.y, 1.0), 0.1));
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
	selected_folder = String();
	sel_type = selection.is_empty() ? SEL_NONE : SelectionType(selection[selection.size() - 1].x);
	sel_index = selection.is_empty() ? -1 : selection[selection.size() - 1].y;
	_track_camera_target();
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
		if (_is_locked(p_type, p_index) || _viewport_skips(p_type, p_index)) {
			return;
		}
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
		if (String(Dictionary(objects[i]).get("kind", "")) == "terrain_3d") {
			continue; // A patch lies under most marquees; click it to select it.
		}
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
	const bool timing = StudioEditTiming::enabled();
	const uint64_t pick_start = timing ? StudioEditTiming::now() : 0;
	uint64_t terrain_usec = 0;
	int terrain_count = 0;
	auto test_box = [&](const Transform3D &p_xf, const AABB &p_box, SelectionType p_type, int p_index) {
		if (_is_locked(p_type, p_index) || _viewport_skips(p_type, p_index)) {
			return; // Clicks go through locked items, and through tiles while Lock Tiles is on.
		}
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
		if (String(object.get("kind", "")) == "terrain_3d") {
			// The surface itself: its box would take clicks on everything standing on it.
			real_t distance = 0;
			if (!_is_locked(SEL_OBJECT, i) && !_viewport_skips(SEL_OBJECT, i)) {
				const uint64_t grid_start = timing ? StudioEditTiming::now() : 0;
				const StudioTerrain::Grid grid = StudioTerrain::read_grid(object);
				if (timing) {
					terrain_usec += StudioEditTiming::now() - grid_start;
					terrain_count++;
				}
				if (StudioTerrain::raycast(grid, origin, dir, distance) && distance < best) {
					best = distance;
					r_type = SEL_OBJECT;
					r_index = i;
					found = true;
				}
			}
		} else if (String(object.get("kind", "")) == "scatter_3d") {
			test_box(object_transform(object), AABB(Vector3(-0.2, -0.2, -0.2), Vector3(0.4, 0.4, 0.4)), SEL_OBJECT, i);
		} else if (String(object.get("kind", "")) != "crowd_zone_3d" && String(object.get("kind", "")) != "reflection_probe") {
			test_box(object_transform(object), _pick_bounds(object), SEL_OBJECT, i);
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
		if (camera_mode && !camera_target_id.is_empty() && String(marker.get("id", "")) == camera_target_id) {
			continue; // The view is inside this marker's box; it would take every click.
		}
		test_box(item_transform(marker), AABB(Vector3(-0.3, -0.25, -0.3), Vector3(0.6, 0.5, 0.6)), SEL_MARKER, i);
	}
	if (!camera_mode) {
		test_box(item_transform(_camera()), AABB(Vector3(-0.35, -0.3, -0.45), Vector3(0.7, 0.6, 0.9)), SEL_CAMERA, 0);
	}
	// Crowd zones are large boxes around other things: picked only when nothing else is under the mouse.
	for (int i = 0; i < objects.size() && !found; i++) {
		const Dictionary object = objects[i];
		if (String(object.get("kind", "")) == "crowd_zone_3d" || String(object.get("kind", "")) == "reflection_probe" || String(object.get("kind", "")) == "scatter_3d") {
			test_box(object_transform(object), _object_bounds(object), SEL_OBJECT, i);
		}
	}
	if (timing) {
		print_line(vformat("[shika-timing] _pick %.2f ms (objects=%d, terrain re-parse %.2f ms for %d patches)", StudioEditTiming::ms_since(pick_start), objects.size(), terrain_usec / 1000.0, terrain_count));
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
	if (tile_stamp_button->is_pressed() && _stamp_input(p_event)) {
		viewport->accept_event();
		return;
	}
	const Ref<InputEventMouse> pointer = p_event;
	if (pointer.is_valid() && terrain_panel->is_sculpting()) {
		Node3D *world = Object::cast_to<Node3D>(ObjectDB::get_instance(walk_overlay_world));
		Node3D *holder = world ? find_object_node(world, _selected().get("id", "")) : nullptr;
		if (terrain_panel->sculpt_input(p_event, viewport->get_ray_origin(pointer->get_position()), viewport->get_ray_direction(pointer->get_position()), holder)) {
			viewport->accept_event();
			return;
		}
	}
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
}

void StudioScene3DEditor::input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_null() || key->get_keycode() != Key::TAB || key->is_command_or_control_pressed() || key->is_alt_pressed() || !is_visible_in_tree() || StudioGizmo3D::text_field_has_focus(get_viewport())) {
		return;
	}
	// Ours when focus is here (or nowhere) or the mouse is over the editor; other docks keep their Tab.
	const Control *focus = get_viewport()->gui_get_focus_owner();
	if (focus && focus != this && !is_ancestor_of(focus) && !get_global_rect().has_point(get_global_mouse_position())) {
		return;
	}
	if (key->is_pressed() && !key->is_echo() && scene_open && !viewport->is_flying()) {
		_set_camera_mode(!camera_mode);
	}
	get_viewport()->set_input_as_handled(); // Held Tab never walks the buttons.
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
	} else if (command && code == Key::L) {
		_set_selection_locked(!key->is_shift_pressed());
	} else if (command) {
		handled = false;
	} else if (code == Key::KEY_DELETE || code == Key::BACKSPACE) {
		_delete_selected();
	} else if (code == Key::V) {
		_set_gizmo_mode(StudioGizmo3D::MODE_SELECT);
	} else if (code == Key::ESCAPE) {
		if (viewport_fullscreen) {
			_set_viewport_fullscreen(false);
		} else if (tile_stamp_button->is_pressed()) {
			tile_stamp_button->set_pressed(false); // Emits toggled.
		} else if (gizmo.get_mode() == StudioGizmo3D::MODE_SELECT) {
			_select(SEL_NONE, -1);
		} else {
			_set_gizmo_mode(StudioGizmo3D::MODE_SELECT);
		}
	} else if (code == Key::M || code == Key::E) {
		_set_gizmo_mode(StudioGizmo3D::MODE_MOVE); // M stays as an alias; E is not seen while the right button flies.
	} else if (code == Key::R) {
		_set_gizmo_mode(StudioGizmo3D::MODE_ROTATE);
	} else if (code == Key::T) {
		_set_gizmo_mode(StudioGizmo3D::MODE_SCALE);
	} else if (code == Key::G) {
		_frame_selection();
	} else if (code == Key::F) {
		_set_viewport_fullscreen(!viewport_fullscreen);
	} else if (code == Key::QUOTELEFT) {
		_set_outlines_enabled(!outlines_enabled);
	} else if (code == Key::END) {
		_snap_to_floor();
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
	if (item.is_empty() || _is_locked(sel_type, sel_index)) {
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
		const AABB bounds = _object_bounds(item);
		state.extent = bounds.size * state.size;
		state.center_offset = bounds.get_center() * state.size;
		state.relative = true;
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
// Rotate turns them about the primary's position, Scale multiplies each one's own scale or size and anchors
// each one's end opposite the dragged handle (its centre with Alt).
void StudioScene3DEditor::gizmo_set_state(const StudioGizmo3D::State &p_state) {
	const StudioGizmo3D::Mode mode = gizmo.get_mode();
	const Vector3 offset = p_state.position - group_start_state.position;
	const Basis turn = _degrees_basis(p_state.rotation_deg) * _degrees_basis(group_start_state.rotation_deg).inverse();
	if (drag_undo_pending) {
		// A jitter that snaps back to where it started edits nothing: no undo step, redo kept, no rebuild.
		if (p_state.position.is_equal_approx(group_start_state.position) && p_state.size.is_equal_approx(group_start_state.size) && turn.is_equal_approx(Basis())) {
			return;
		}
		drag_undo_pending = false;
		last_undo_key = String();
		_push_snapshot(drag_undo_snapshot);
		drag_undo_snapshot = Dictionary();
	}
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
		if (item.is_empty() || _is_locked(type, selection[k].y)) {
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
		if (mode != StudioGizmo3D::MODE_MOVE && String(item.get("kind", "")) == "terrain_3d") {
			continue; // Terrain only moves.
		}
		if (mode == StudioGizmo3D::MODE_MOVE) {
			set_vec3(item, "position", start_position + offset);
		} else if (mode == StudioGizmo3D::MODE_ROTATE) {
			set_vec3(item, "position", group_start_state.position + turn.xform(start_position - group_start_state.position));
			set_vec3(item, "rotation_deg", _basis_degrees(turn * _degrees_basis(get_vec3(start_item, "rotation_deg"))));
		} else if (mode == StudioGizmo3D::MODE_SCALE && type == SEL_OBJECT) {
			const Vector3 start_size = group_start_state.size;
			const Vector3 ratio(p_state.size.x / MAX(start_size.x, 0.0001), p_state.size.y / MAX(start_size.y, 0.0001), p_state.size.z / MAX(start_size.z, 0.0001));
			const Vector3 own = get_vec3(start_item, size_key, size_key == "size" ? Vector3(1, 2, 1) : Vector3(1, 1, 1));
			const Vector3 resized = (own * ratio).maxf(0.01);
			StudioGizmo3D::State follower;
			follower.position = start_position;
			follower.rotation_deg = get_vec3(start_item, "rotation_deg");
			if (size_key == "size") {
				follower.extent = own;
			} else {
				const AABB bounds = _object_bounds(start_item);
				follower.extent = bounds.size * own;
				follower.center_offset = bounds.get_center() * own;
			}
			set_vec3(item, size_key, resized);
			set_vec3(item, "position", gizmo.resize_position(follower, Vector3(resized.x / MAX(own.x, 0.0001), resized.y / MAX(own.y, 0.0001), resized.z / MAX(own.z, 0.0001))));
		}
	}
	// Trigger volumes attached to a moved object (attach_to) move by the same amount, unless selected too.
	const Array all_objects = _array("objects");
	for (int i = 0; i < all_objects.size(); i++) {
		Dictionary attached = all_objects[i];
		const String attach_to = String(attached.get("attach_to", ""));
		if (String(attached.get("kind", "")) != "trigger_3d" || attach_to.is_empty() || !moved_from.has(attach_to) || _is_selected(SEL_OBJECT, i) || _is_locked(SEL_OBJECT, i)) {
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
	// Moving one node per item, not rebuilding the world, keeps a drag smooth in a big scene. What depends on
	// positions (shadows, god rays, resized volumes) catches up in gizmo_drag_end().
	_sync_start();
	_set_dirty(true);
	_fill_fields();
	_move_world_nodes();
	drag_rebuild_pending = true;
}

static void _find_drag_nodes(Node *p_world, HashMap<String, Vector<Node3D *>> &r_nodes) {
	for (int i = 0; p_world && i < p_world->get_child_count(); i++) {
		Node3D *child = Object::cast_to<Node3D>(p_world->get_child(i));
		if (child && child->has_meta(SNAME("studio_drag_key"))) {
			r_nodes[String(child->get_meta(SNAME("studio_drag_key")))].push_back(child);
		}
	}
}

void StudioScene3DEditor::_move_world_nodes() {
	Node3D *world = viewport->get_prop();
	HashMap<String, Vector<Node3D *>> nodes;
	_find_drag_nodes(world, nodes);
	const auto place = [&](const String &p_key, const Transform3D &p_xf) {
		if (const Vector<Node3D *> *found = nodes.getptr(p_key)) {
			for (Node3D *node : *found) {
				node->set_transform(p_xf);
			}
		}
	};
	const Array objects = _array("objects");
	const auto place_object = [&](int p_index) {
		const String key = "object:" + itos(p_index);
		if (!nodes.has(key)) {
			return;
		}
		const Dictionary object = objects[p_index];
		Node3D *holder = nodes[key][0];
		if (holder->has_meta(SNAME("studio_batch_node"))) {
			editable_object_node(world, object); // A batched tile gets its own mesh first.
		}
		// A physics body can't be scaled, so its holder never is.
		holder->set_transform(StudioPropBuilder::find_body(holder) ? item_transform(object) : object_transform(object));
	};
	for (const Vector2i &entry : selection) {
		if (_is_locked(SelectionType(entry.x), entry.y)) {
			continue;
		}
		const Dictionary item = _item(SelectionType(entry.x), entry.y);
		if (item.is_empty()) {
			continue;
		}
		if (entry.x == SEL_OBJECT) {
			place_object(entry.y);
		} else if (entry.x == SEL_LIGHT) {
			place("light:" + itos(entry.y), item_transform(item));
		} else if (entry.x == SEL_MARKER) {
			place("marker:" + itos(entry.y), item_transform(item));
		} else if (entry.x == SEL_CAMERA) {
			place("camera", item_transform(item));
		}
	}
	// Triggers that follow a moved object.
	for (int i = 0; i < objects.size(); i++) {
		const Dictionary object = objects[i];
		if (String(object.get("kind", "")) == "trigger_3d" && !String(object.get("attach_to", "")).is_empty()) {
			place_object(i);
		}
	}
	_apply_camera_mode();
	_update_selection_box();
}

static bool _holds_light(Node *p_node) {
	if (Object::cast_to<Light3D>(p_node)) {
		return true;
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		if (_holds_light(p_node->get_child(i))) {
			return true;
		}
	}
	return false;
}

bool StudioScene3DEditor::_try_update_changed(const char *p_caller) {
	Node3D *world = viewport->get_prop();
	if (!scene_open || drag_active || !world || built_scene.is_empty()) {
		return false;
	}
	const uint64_t start = StudioEditTiming::enabled() ? StudioEditTiming::now() : 0;
	Dictionary rest = scene.duplicate(false);
	Dictionary built_rest = built_scene.duplicate(false);
	for (const char *key : { "objects", "folders" }) { // Folders only group and lock: no part of the world.
		rest.erase(key);
		built_rest.erase(key);
	}
	const Array objects = _array("objects");
	const Array built_objects = built_scene.get("objects", Array());
	if (rest != built_rest || objects.size() != built_objects.size()) {
		return false;
	}
	HashMap<String, Vector<Node3D *>> nodes;
	_find_drag_nodes(world, nodes);
	bool changed = false;
	Vector<Node3D *> moved;
	Vector<Transform3D> transforms;
	Vector<int> replaced;
	Vector<Node3D *> replaced_holders;
	Vector<Node3D *> probe_holders;
	const char *const move_keys[] = { "position", "rotation_deg", "scale" };
	const char *const replace_keys[] = { "opacity", "prop_id", "prop", "name" };
	for (int i = 0; i < objects.size(); i++) {
		const Dictionary object = objects[i];
		const Dictionary built = built_objects[i];
		const Vector<Node3D *> *found = nodes.getptr("object:" + itos(i));
		if (found && String(object.get("kind", "")) == "reflection_probe") {
			probe_holders.push_back((*found)[0]);
		}
		if (object == built) {
			continue;
		}
		changed = true;
		Dictionary other = object.duplicate(false);
		Dictionary built_other = built.duplicate(false);
		const auto differs = [&](const char *p_key) {
			const bool differ = object.has(p_key) != built.has(p_key) || object.get(p_key, Variant()) != built.get(p_key, Variant());
			other.erase(p_key);
			built_other.erase(p_key);
			return differ;
		};
		differs("editor_locked"); // Editor state only: nothing in the world shows it.
		differs("folder_id");
		bool move = false;
		bool replace = false;
		for (const char *key : move_keys) {
			move = differs(key) || move;
		}
		for (const char *key : replace_keys) {
			replace = differs(key) || replace;
		}
		// The ID is among the other keys, so a reordered list fails here too.
		if (other != built_other) {
			return false;
		}
		if (!move && !replace) {
			continue;
		}
		if (String(object.get("kind", "")) != "prop_3d" || object_moves(object) || !found) {
			return false;
		}
		Node3D *holder = (*found)[0];
		if (StudioPropBuilder::find_body(holder) || _holds_light(holder)) {
			return false;
		}
		// Shadows, scatter and god ray clipping come from the walk solids: a prop without any changes none of them.
		Vector<WalkSolid> solids;
		append_walk_solids(built, solids);
		append_walk_solids(object, solids);
		if (!solids.is_empty()) {
			return false;
		}
		if (replace) {
			replaced.push_back(i);
			replaced_holders.push_back(holder);
		} else {
			moved.push_back(holder);
			transforms.push_back(object_transform(object));
		}
	}
	// Nothing differing may still mean a file changed, so that rebuilds too.
	if (!changed) {
		return false;
	}
	// Build every replacement before touching the world, so a fallback leaves it as it was.
	Vector<Node3D *> fresh_holders;
	Dictionary normalized;
	bool usable = true;
	if (!replaced.is_empty()) {
		normalized = normalize(scene);
		usable = Array(normalized["objects"]).size() == objects.size();
		for (int i = 0; usable && i < replaced.size(); i++) {
			Node3D *fresh = build_object_node(normalized, replaced[i]);
			fresh_holders.push_back(fresh);
			usable = !StudioPropBuilder::find_body(fresh) && !_holds_light(fresh);
		}
	}
	if (!usable || built_generation != StudioPropBuilder::get_cache_generation()) {
		for (Node3D *fresh : fresh_holders) {
			memdelete(fresh);
		}
		return false;
	}
	for (int i = 0; i < moved.size(); i++) {
		moved[i]->set_transform(transforms[i]);
	}
	if (!replaced.is_empty()) {
		const Variant environment = preview_wind ? normalized.get("environment", Variant()) : Variant();
		const Dictionary wind = StudioFoliage::effective_wind(environment);
		for (int i = 0; i < fresh_holders.size(); i++) {
			StudioFoliage::apply_wind(fresh_holders[i], wind);
			const int at = replaced_holders[i]->get_index();
			world->remove_child(replaced_holders[i]);
			replaced_holders[i]->queue_free();
			world->add_child(fresh_holders[i]);
			world->move_child(fresh_holders[i], at);
		}
	}
	// An "update once" probe keeps its old capture when something else changes: a fresh copy captures again.
	int recaptured = 0;
	if (!moved.is_empty() || !replaced.is_empty()) {
		for (Node3D *holder : probe_holders) {
			for (int i = 0; i < holder->get_child_count(); i++) {
				if (ReflectionProbe *probe = Object::cast_to<ReflectionProbe>(holder->get_child(i))) {
					Node *fresh = probe->duplicate();
					holder->remove_child(probe);
					memdelete(probe);
					holder->add_child(fresh);
					recaptured++;
					break;
				}
			}
		}
	}
	built_scene = scene.duplicate(true);
	_refresh_walk_overlay();
	_apply_outline_visibility();
	_update_selection_box(); // Picking bounds are keyed by the prop, so bounds_cache stays good.
	_apply_camera_mode();
	if (StudioEditTiming::enabled()) {
		if (replaced.is_empty()) {
			print_line(vformat("[shika-timing] move_only caller=%s moved=%d probes=%d %.2f ms", p_caller, moved.size(), recaptured, StudioEditTiming::ms_since(start)));
		} else {
			print_line(vformat("[shika-timing] replace_holders caller=%s replaced=%d moved=%d probes=%d %.2f ms", p_caller, replaced.size(), moved.size(), recaptured, StudioEditTiming::ms_since(start)));
		}
	}
	return true;
}

void StudioScene3DEditor::gizmo_drag_end() {
	drag_active = false;
	drag_undo_pending = false;
	drag_undo_snapshot = Dictionary();
	if (drag_rebuild_pending) {
		drag_rebuild_pending = false;
		if (!_try_update_changed()) {
			_rebuild_world();
		}
	} else {
		_update_selection_box(); // Nothing moved; the outline and its listeners still refresh.
	}
}

void StudioScene3DEditor::gizmo_drag_begin() {
	drag_active = true;
	drag_undo_pending = true;
	drag_undo_snapshot = scene.duplicate(true);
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
	// Sprite Media is a sprite_2d that carries the media_* keys.
	Dictionary object = default_object(p_kind == "sprite_media" ? String("sprite_2d") : p_kind);
	if (p_kind == "sprite_media") {
		apply_sprite_media_defaults(object);
		object["name"] = TTR("Sprite Media");
	}
	object["id"] = _unique_object_id();
	if (!p_prop_id.is_empty()) {
		object["prop_id"] = p_prop_id;
	}
	if (!p_name.is_empty()) {
		object["name"] = p_name;
	}
	// A zone or a probe box stands on the ground.
	set_vec3(object, "position", p_kind == "crowd_zone_3d" ? at + Vector3(0, 1, 0) : (p_kind == "reflection_probe" ? at + Vector3(0, 2, 0) : (p_kind == "scatter_3d" ? at + Vector3(0, 1, 0) : at)));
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
	const Dictionary active = _active_camera();
	const Transform3D from = camera_mode ? item_transform(active) : viewport->get_camera_transform();
	Dictionary marker = default_marker(vformat("marker_%d", number), from, double((camera_mode ? active : camera).get("fov", 30.0)));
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
	PopupMenu *media = Object::cast_to<PopupMenu>(p_menu->get_node_or_null(NodePath("Media")));
	if (!media) {
		media = memnew(PopupMenu);
		media->set_name("Media");
		media->add_item(TTR("Static Image (2D Cutout)"), MENU_ADD_SPRITE);
		media->add_item(TTR("Sprite Media (Animated Sheet)"), MENU_ADD_SPRITE_MEDIA);
		media->connect("id_pressed", callable_mp(this, &StudioScene3DEditor::_menu_id_pressed));
		p_menu->add_child(media);
	}
	p_menu->add_submenu_node_item(TTR("Add Media"), media);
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
	p_menu->add_item(TTR("Add Reflection Probe"), MENU_ADD_PROBE);
	p_menu->add_item(TTR("Add Decal"), MENU_ADD_DECAL);
	p_menu->add_item(TTR("Add Vegetation Scatter"), MENU_ADD_SCATTER);
	p_menu->add_item(TTR("Add Terrain"), MENU_ADD_TERRAIN);
	p_menu->add_item(TTR("Add Camera Angle Marker"), MENU_ADD_MARKER);
}

void StudioScene3DEditor::_context_menu_requested(const Vector2 &p_position) {
	if (!scene_open) {
		return;
	}
	has_place_point = true;
	place_point = _ground_point_at(p_position);
	_popup_context_menu(viewport->get_screen_position() + p_position);
}

bool StudioScene3DEditor::_is_locked(SelectionType p_type, int p_index) const {
	if (p_type != SEL_OBJECT && p_type != SEL_LIGHT) {
		return false;
	}
	return is_item_locked(scene, _item(p_type, p_index));
}

void StudioScene3DEditor::_set_selection_locked(bool p_locked) {
	if (selection.is_empty() && !selected_folder.is_empty()) {
		_set_folder_locked(selected_folder, p_locked);
		return;
	}
	Vector<Dictionary> targets;
	for (const Vector2i &entry : selection) {
		const SelectionType type = SelectionType(entry.x);
		const Dictionary item = _item(type, entry.y);
		if ((type == SEL_OBJECT || type == SEL_LIGHT) && !item.is_empty() && item.get("editor_locked", false).booleanize() != p_locked) {
			targets.push_back(item);
		}
	}
	if (targets.is_empty()) {
		if (!p_locked) {
			for (const Vector2i &entry : selection) {
				if (_is_locked(SelectionType(entry.x), entry.y)) {
					_set_status(TTR("It's in a locked folder: unlock the folder."));
					break;
				}
			}
		}
		return;
	}
	_push_undo();
	for (Dictionary &target : targets) {
		target["editor_locked"] = p_locked;
	}
	_after_lock_edit();
	_set_status(p_locked ? TTR("Locked. Clicks go through it; select it in the hierarchy to inspect or unlock it.") : TTR("Unlocked."));
}

void StudioScene3DEditor::_unlock_all() {
	Vector<Dictionary> targets;
	const char *lists[] = { "objects", "lights", "folders" };
	for (const char *key : lists) {
		const Array list = _array(key);
		for (int i = 0; i < list.size(); i++) {
			if (Dictionary(list[i]).get("editor_locked", false).booleanize()) {
				targets.push_back(list[i]);
			}
		}
	}
	if (targets.is_empty()) {
		return;
	}
	const int count = targets.size();
	_push_undo(); // Copies the scene; the targets still point into the live one.
	for (Dictionary &target : targets) {
		target["editor_locked"] = false;
	}
	_after_lock_edit();
	_set_status(vformat(TTR("Unlocked %d item(s) and folder(s)."), count));
}

void StudioScene3DEditor::_menu_id_pressed(int p_id) {
	switch (p_id) {
		case MENU_ADD_PROP:
			_open_prop_picker(); // Keeps the place point until a prop is picked.
			return;
		case MENU_ADD_SPRITE:
			_add_object("sprite_2d");
			break;
		case MENU_ADD_SPRITE_MEDIA:
			_add_object("sprite_media");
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
		case MENU_ADD_PROBE:
			_add_object("reflection_probe");
			break;
		case MENU_ADD_DECAL:
			_add_object("decal_3d");
			break;
		case MENU_ADD_SCATTER:
			_add_object("scatter_3d");
			break;
		case MENU_ADD_TERRAIN:
			_add_object("terrain_3d");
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
		case MENU_LOCK:
			_set_selection_locked(true);
			break;
		case MENU_UNLOCK:
			_set_selection_locked(false);
			break;
		case MENU_UNLOCK_ALL:
			_unlock_all();
			break;
		case MENU_NEW_FOLDER:
			_new_folder();
			break;
		case MENU_GROUP:
			_group_selection();
			break;
		case MENU_UNGROUP:
			_ungroup();
			break;
		case MENU_RENAME:
			_rename_pressed();
			break;
		default:
			break;
	}
	has_place_point = false;
}

void StudioScene3DEditor::_fold_toggled(bool p_pressed, int p_section) {
	Button *button = p_section == 0 ? scene_fold_button : (p_section == 1 ? environment_fold_button : palette_fold_button);
	Control *frame = p_section == 0 ? scene_frame : (p_section == 1 ? environment_frame : palette_frame);
	StudioUiFx::animate_panel_reveal(frame, p_pressed); // A short fade (instant while the editor is built).
	button->set_text(String::utf8(p_pressed ? "▾ " : "▸ ") + (p_section == 0 ? TTR("Scene Settings") : (p_section == 1 ? TTR("Environment & Lighting") : TTR("Tileset Palette"))));
}

// ---------------------------------------------------------------------------------------------
// Lock Tiles: floor and wall tiles stay put while props, lights and triggers on top of them are picked.

bool StudioScene3DEditor::_viewport_skips(SelectionType p_type, int p_index) const {
	if (p_type != SEL_OBJECT || !lock_tiles_button || !lock_tiles_button->is_pressed() || tile_stamp_button->is_pressed()) {
		return false;
	}
	return String(_item(SEL_OBJECT, p_index).get("kind", "")) == "tile_3d";
}

void StudioScene3DEditor::_lock_tiles_toggled(bool p_pressed) {
	if (EditorSettings::get_singleton()) {
		EditorSettings::get_singleton()->set_project_metadata("studio_scene3d", "lock_tiles", p_pressed);
	}
	_update_lock_tiles_button();
	_set_status(p_pressed ? TTR("Lock Tiles on: viewport clicks pass through tiles (the hierarchy still selects them).") : TTR("Lock Tiles off: tiles can be clicked and moved in the viewport."));
}

void StudioScene3DEditor::_update_lock_tiles_button() {
	const bool stamping = tile_stamp_button && tile_stamp_button->is_pressed();
	lock_tiles_button->set_disabled(stamping);
	lock_tiles_button->set_tooltip_text(stamping ? TTR("Bypassed while Tile Stamp is on.") : TTR("Viewport clicks and box selects pass through placed tiles, so props, lights and triggers on them are easy to pick. Tiles can still be selected in the Scene Hierarchy."));
}

// Tile stamping: with Tile Stamp on, a click or drag paints the palette's tile on a tile-sized grid
// (replacing what's in the cell) and Ctrl erases. One stroke is one undo step.

void StudioScene3DEditor::_stamp_toggled(bool p_pressed) {
	_end_stroke();
	_update_lock_tiles_button();
	if (!p_pressed) {
		_set_status(TTR("Tile Stamp off."));
		return;
	}
	tile_palette->refresh();
	palette_fold_button->set_pressed(true);
	_set_gizmo_mode(StudioGizmo3D::MODE_SELECT);
	_set_status(tile_palette->has_region() ? TTR("Tile Stamp: click or drag to paint, Ctrl+drag to erase, Esc to stop.") : TTR("Tile Stamp: add or pick a tileset in the Tileset Palette."));
}

// True when the event was part of stamping.
bool StudioScene3DEditor::_stamp_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid() && button->get_button_index() == MouseButton::LEFT) {
		if (button->is_pressed()) {
			if (_begin_stroke(button->get_position(), button->is_command_or_control_pressed())) {
				_stroke_to(button->get_position());
			}
		} else {
			_end_stroke();
		}
		return true;
	}
	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid() && stroke_active) {
		if (motion->get_button_mask().has_flag(MouseButtonMask::LEFT)) {
			_stroke_to(motion->get_position());
		} else {
			_end_stroke();
		}
		return true;
	}
	return false;
}

// The unlocked tile under p_pos, or -1.
int StudioScene3DEditor::_tile_under(const Point2 &p_pos, real_t &r_distance) const {
	const Vector3 origin = viewport->get_ray_origin(p_pos);
	const Vector3 dir = viewport->get_ray_direction(p_pos);
	const Array objects = _array("objects");
	int found = -1;
	r_distance = Math::INF;
	for (int i = 0; i < objects.size(); i++) {
		const Dictionary object = objects[i];
		if (String(object.get("kind", "")) != "tile_3d" || _is_locked(SEL_OBJECT, i)) {
			continue;
		}
		const Transform3D xf = object_transform(object);
		const Transform3D inverse = xf.affine_inverse();
		Vector3 clip;
		bool inside = false;
		if (_object_bounds(object).find_intersects_ray(inverse.xform(origin), inverse.basis.xform(dir), inside, &clip)) {
			const real_t distance = origin.distance_to(xf.xform(clip));
			if (distance < r_distance) {
				r_distance = distance;
				found = i;
			}
		}
	}
	return found;
}

bool StudioScene3DEditor::_begin_stroke(const Point2 &p_pos, bool p_erase) {
	_end_stroke();
	_select(SEL_NONE, -1); // Painting and erasing move object indices around.
	stroke_erasing = p_erase;
	stroke_pushed = false;
	if (!p_erase) {
		stroke_tile = tile_palette->make_tile_fields();
		if (stroke_tile.is_empty()) {
			_set_status(TTR("Pick a tile in the Tileset Palette first."));
			return false;
		}
		const real_t floor_y = double(scene.get("floor_height", 0.0));
		stroke_plane = Plane(Vector3(0, 1, 0), floor_y);
		if (String(stroke_tile["orientation"]) == "wall") {
			const double yaw = Array(stroke_tile["rotation_deg"])[1];
			const Vector3 normal = Basis(Vector3(0, 1, 0), Math::deg_to_rad(yaw)).xform(Vector3(0, 0, 1)).snappedf(0.000001);
			// Building on from a wall tile keeps its plane; else the wall stands where the ground was clicked.
			real_t distance = 0;
			const int under = _tile_under(p_pos, distance);
			real_t offset = 0;
			const Dictionary tile = under >= 0 ? _item(SEL_OBJECT, under) : Dictionary();
			if (String(tile.get("orientation", "")) == "wall" && Math::abs(get_vec3(tile, "rotation_deg").y - real_t(yaw)) < 0.5) {
				offset = normal.dot(get_vec3(tile, "position"));
			} else {
				Vector3 ground;
				if (!stroke_plane.intersects_ray(viewport->get_ray_origin(p_pos), viewport->get_ray_direction(p_pos), &ground)) {
					return false;
				}
				offset = Math::snapped(normal.dot(ground), _grid());
			}
			stroke_plane = Plane(normal, offset);
		}
	}
	stroke_active = true;
	return true;
}

void StudioScene3DEditor::_stroke_to(const Point2 &p_pos) {
	if (!stroke_active || !scene_open) {
		return;
	}
	Array objects = _array("objects");
	if (stroke_erasing) {
		real_t distance = 0;
		const int under = _tile_under(p_pos, distance);
		if (under < 0) {
			return;
		}
		if (!stroke_pushed) {
			_push_undo();
			stroke_pushed = true;
			objects = _array("objects");
		}
		objects.remove_at(under);
		_set_dirty(true);
		_rebuild_world();
		return;
	}
	const real_t floor_y = double(scene.get("floor_height", 0.0));
	const Array size = stroke_tile["size"];
	const real_t width = MAX(double(size[0]), 0.01);
	const real_t height = MAX(double(size[1]), 0.01);
	const bool wall = String(stroke_tile["orientation"]) == "wall";
	const Vector3 origin = viewport->get_ray_origin(p_pos);
	const Vector3 dir = viewport->get_ray_direction(p_pos);
	Vector3 hit;
	if (wall && Math::abs(dir.dot(stroke_plane.normal)) < real_t(0.15)) {
		// The wall is seen edge-on: follow the ground instead.
		if (!Plane(Vector3(0, 1, 0), floor_y).intersects_ray(origin, dir, &hit)) {
			return;
		}
		hit = stroke_plane.project(hit);
	} else if (!stroke_plane.intersects_ray(origin, dir, &hit)) {
		return;
	}
	Vector3 position;
	double yaw = 0;
	if (wall) {
		yaw = Array(stroke_tile["rotation_deg"])[1];
		const Vector3 right = Basis(Vector3(0, 1, 0), Math::deg_to_rad(yaw)).xform(Vector3(1, 0, 0)).snappedf(0.000001);
		const real_t along = (Math::floor(right.dot(hit) / width) + real_t(0.5)) * width;
		const real_t row = MAX(Math::floor((hit.y - floor_y) / height + real_t(0.001)), real_t(0));
		position = right * along + stroke_plane.normal * stroke_plane.d + Vector3(0, floor_y + row * height, 0);
	} else {
		position = Vector3((Math::floor(hit.x / width) + real_t(0.5)) * width, floor_y, (Math::floor(hit.z / height) + real_t(0.5)) * height);
	}

	int existing = -1;
	for (int i = 0; i < objects.size() && existing < 0; i++) {
		const Dictionary object = objects[i];
		if (String(object.get("kind", "")) != "tile_3d" || String(object.get("orientation", "floor")) != String(stroke_tile["orientation"]) || get_vec3(object, "position").distance_to(position) > real_t(0.01)) {
			continue;
		}
		if (!wall || Math::abs(get_vec3(object, "rotation_deg").y - real_t(yaw)) < 0.5) {
			existing = i;
		}
	}
	static const char *PAINTED_KEYS[] = { "tileset_id", "texture_path", "uv_rect", "size", "has_collision" };
	if (existing >= 0) {
		if (_is_locked(SEL_OBJECT, existing)) {
			return;
		}
		const Dictionary object = objects[existing];
		bool same = true;
		for (const char *key : PAINTED_KEYS) {
			same = same && object.get(key, Variant()) == stroke_tile[key];
		}
		if (same) {
			return;
		}
	}
	if (!stroke_pushed) {
		_push_undo();
		stroke_pushed = true;
	}
	objects = _array("objects");
	if (existing >= 0) {
		Dictionary object = objects[existing];
		for (const char *key : PAINTED_KEYS) {
			object[key] = stroke_tile[key].duplicate(true);
		}
		object["name"] = stroke_tile["name"];
	} else {
		Dictionary object = default_object("tile_3d");
		object.merge(stroke_tile.duplicate(true), true);
		object["id"] = _unique_object_id();
		set_vec3(object, "position", position);
		objects.push_back(object);
		scene["objects"] = objects;
	}
	_set_dirty(true);
	_rebuild_world();
}

void StudioScene3DEditor::_end_stroke() {
	if (!stroke_active) {
		return;
	}
	stroke_active = false;
	if (stroke_pushed) {
		stroke_pushed = false;
		_sync_start();
		_rebuild_tree();
		_fill_fields();
	}
}

// Gives the selected tiles the palette's picked region and settings (they stay where they are).
void StudioScene3DEditor::_apply_tile_pressed() {
	const Dictionary fields = tile_palette->make_tile_fields();
	if (fields.is_empty()) {
		_set_status(TTR("Pick a tile in the Tileset Palette first."));
		return;
	}
	Vector<int> targets;
	for (const Vector2i &entry : selection) {
		if (entry.x == SEL_OBJECT && String(_item(SEL_OBJECT, entry.y).get("kind", "")) == "tile_3d" && !_is_locked(SEL_OBJECT, entry.y)) {
			targets.push_back(entry.y);
		}
	}
	if (targets.is_empty()) {
		return;
	}
	_push_undo();
	static const char *KEYS[] = { "name", "tileset_id", "texture_path", "uv_rect", "size", "orientation", "has_collision" };
	for (const int index : targets) {
		Dictionary object = _item(SEL_OBJECT, index);
		for (const char *key : KEYS) {
			object[key] = fields[key].duplicate(true);
		}
	}
	bounds_cache.clear();
	_after_edit(true);
}

void StudioScene3DEditor::_floor_from_palette_pressed() {
	if (!scene_open) {
		return;
	}
	Dictionary floor = tile_palette->make_floor_texture();
	if (floor.is_empty()) {
		palette_fold_button->set_pressed(true);
		_set_status(TTR("Pick a tile in the Tileset Palette first."));
		return;
	}
	_push_undo();
	if (scene.has("floor_texture")) {
		floor["extent"] = Dictionary(scene["floor_texture"]).get("extent", floor["extent"]);
	}
	scene["floor_texture"] = floor;
	_after_edit(false);
}

Vector3 StudioScene3DEditor::_ground_point_at(const Point2 &p_pos) const {
	Vector3 point;
	return _surface_point(p_pos, point) ? point : _placement_point();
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
		if (item.is_empty() || entry.x == SEL_CAMERA || _is_locked(SelectionType(entry.x), entry.y)) {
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
		if (copy.has("folder_id") && find_folder(scene, copy["folder_id"]).is_empty()) {
			copy.erase("folder_id"); // Pasted from another file.
		}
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
	if (scene_open && selection.is_empty() && !selected_folder.is_empty()) {
		_duplicate_folder(selected_folder);
		return;
	}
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
	if (scene_open && selection.is_empty() && !selected_folder.is_empty()) {
		_delete_folder(selected_folder);
		return;
	}
	PackedInt32Array object_indices;
	PackedInt32Array light_indices;
	PackedInt32Array marker_indices;
	for (const Vector2i &entry : selection) {
		if (_item(SelectionType(entry.x), entry.y).is_empty() || _is_locked(SelectionType(entry.x), entry.y)) {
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
		if (item.is_empty() || _is_locked(SEL_OBJECT, entry.y)) {
			continue;
		}
		const AABB own = object_transform(item).xform(_object_bounds(item));
		real_t floor_y = 0.0;
		for (int i = 0; i < objects.size(); i++) {
			if (_is_selected(SEL_OBJECT, i) && !_is_locked(SEL_OBJECT, i)) {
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
	if (selection.is_empty() && !selected_folder.is_empty()) {
		_frame_folder(selected_folder);
		return;
	}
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
		case F_VEC2: {
			HBoxContainer *row = memnew(HBoxContainer);
			for (int axis = 0; axis < 2; axis++) {
				SpinBox *spin = memnew(SpinBox);
				spin->set_min(spec.min);
				spin->set_max(spec.max);
				spin->set_step(spec.step);
				spin->set_h_size_flags(Control::SIZE_EXPAND_FILL);
				spin->set_prefix(axis == 0 ? "W" : "D");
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

// Enables or disables every input in an inspector row.
static void _set_inputs_enabled(Node *p_node, bool p_enabled) {
	if (SpinBox *spin = Object::cast_to<SpinBox>(p_node)) {
		spin->set_editable(p_enabled);
		return;
	}
	if (LineEdit *edit = Object::cast_to<LineEdit>(p_node)) {
		edit->set_editable(p_enabled);
		return;
	}
	if (BaseButton *button = Object::cast_to<BaseButton>(p_node)) {
		button->set_disabled(!p_enabled);
		return;
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		_set_inputs_enabled(p_node->get_child(i), p_enabled);
	}
}

// ---------------------------------------------------------------------------------------------
// Lighting presets (see STUDIO_SPEC.md, "Lighting presets").

static Button *_tool_button(const char *p_label, const char *p_tooltip); // Defined with the layout below.

void StudioScene3DEditor::_build_preset_bar() {
	Label *label = memnew(Label);
	label->set_text(TTRC("Lighting Preset"));
	environment_grid->add_child(label);
	HBoxContainer *pick_row = memnew(HBoxContainer);
	pick_row->set_h_size_flags(SIZE_EXPAND_FILL);
	preset_option = memnew(OptionButton);
	preset_option->set_h_size_flags(SIZE_EXPAND_FILL);
	preset_option->set_clip_text(true);
	preset_option->set_tooltip_text(TTRC("Built-in presets come first and can't be changed. Your own are saved in res://data/lighting_presets.json."));
	preset_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioScene3DEditor::_update_preset_buttons).unbind(1));
	pick_row->add_child(preset_option);
	preset_apply_button = _tool_button(TTRC("Apply"), TTRC("Set this scene's background, sky, ambient light, fog and glow, and the first Sun's angle, colour, energy and shadows, from the preset (adds a Sun if there's none). SSR, SDFGI, volumetric fog, fog extras, adjustments and depth of field change only if the preset has them. Ctrl+Z undoes it."));
	preset_apply_button->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEditor::_preset_apply_pressed));
	pick_row->add_child(preset_apply_button);
	environment_grid->add_child(pick_row);

	environment_grid->add_child(memnew(Control));
	preset_reset_check = memnew(CheckBox);
	preset_reset_check->set_text(TTRC("Reset effects the preset doesn't define"));
	preset_reset_check->set_tooltip_text(TTRC("Off: applying keeps the scene's SSR, SDFGI, volumetric fog, fog extras, adjustments, ambient / reflected sources and depth of field unless the preset sets them. On: the ones it doesn't set are removed."));
	environment_grid->add_child(preset_reset_check);

	environment_grid->add_child(memnew(Control));
	HFlowContainer *manage_row = memnew(HFlowContainer);
	manage_row->set_h_size_flags(SIZE_EXPAND_FILL);
	Button *save_button = _tool_button(TTRC("Save Current as Preset..."), TTRC("Save this scene's environment and first Sun as a new preset in res://data/lighting_presets.json."));
	save_button->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEditor::_preset_save_pressed));
	manage_row->add_child(save_button);
	preset_overwrite_button = _tool_button(TTRC("Overwrite"), TTRC("Replace the selected preset with this scene's current lighting. Only for your own presets."));
	preset_overwrite_button->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEditor::_preset_overwrite_pressed));
	manage_row->add_child(preset_overwrite_button);
	preset_rename_button = _tool_button(TTRC("Rename..."), TTRC("Rename the selected preset. Only for your own presets."));
	preset_rename_button->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEditor::_preset_rename_pressed));
	manage_row->add_child(preset_rename_button);
	preset_delete_button = _tool_button(TTRC("Delete..."), TTRC("Delete the selected preset. Scenes that used it keep their lighting. Only for your own presets."));
	preset_delete_button->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEditor::_preset_delete_pressed));
	manage_row->add_child(preset_delete_button);
	environment_grid->add_child(manage_row);

	preset_name_dialog = memnew(ConfirmationDialog);
	preset_name_edit = memnew(LineEdit);
	preset_name_edit->set_placeholder(TTRC("Preset name"));
	preset_name_dialog->add_child(preset_name_edit);
	preset_name_dialog->register_text_enter(preset_name_edit);
	preset_name_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioScene3DEditor::_preset_name_confirmed));
	add_child(preset_name_dialog);
	preset_confirm_dialog = memnew(ConfirmationDialog);
	preset_confirm_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioScene3DEditor::_preset_confirm_confirmed));
	add_child(preset_confirm_dialog);

	_refresh_presets();
}

void StudioScene3DEditor::_refresh_presets(const String &p_select_id) {
	if (!preset_option) {
		return;
	}
	String problem;
	const Array presets = StudioLightingPresets::list(&problem);
	preset_option->clear();
	preset_ids.clear();
	int select = 0;
	for (int i = 0; i < presets.size(); i++) {
		const Dictionary preset = presets[i];
		const String id = preset.get("id", "");
		const String name = preset.get("name", id);
		preset_option->add_item(bool(preset.get("builtin", false)) ? vformat(TTR("%s (built-in)"), name) : name);
		preset_ids.push_back(id);
		if (id == p_select_id) {
			select = i;
		}
	}
	if (!presets.is_empty()) {
		preset_option->select(select);
	}
	if (!problem.is_empty()) {
		_set_status(vformat(TTR("Your lighting presets weren't loaded: %s"), problem));
	}
	_update_preset_buttons();
}

String StudioScene3DEditor::_selected_preset_id() const {
	if (!preset_option) {
		return String();
	}
	const int index = preset_option->get_selected();
	return index >= 0 && index < preset_ids.size() ? preset_ids[index] : String();
}

void StudioScene3DEditor::_update_preset_buttons() {
	if (!preset_option) {
		return;
	}
	const String id = _selected_preset_id();
	const bool custom = !id.is_empty() && !StudioLightingPresets::is_builtin(id);
	preset_apply_button->set_disabled(!scene_open || id.is_empty());
	preset_overwrite_button->set_disabled(!scene_open || !custom);
	preset_rename_button->set_disabled(!custom);
	preset_delete_button->set_disabled(!custom);
}

void StudioScene3DEditor::_preset_apply_pressed() {
	const String id = _selected_preset_id();
	const Dictionary preset = StudioLightingPresets::find(id);
	if (!scene_open || preset.is_empty()) {
		return;
	}
	const int lights_before = _array("lights").size();
	_push_undo(String()); // Its own undo step.
	StudioLightingPresets::apply(scene, preset, preset_reset_check->is_pressed());
	const bool added_sun = _array("lights").size() != lights_before;
	_after_edit(added_sun);
	_set_status(added_sun ? vformat(TTR("Applied the lighting preset %s and added a Sun. Ctrl+Z undoes it."), String(preset.get("name", id))) : vformat(TTR("Applied the lighting preset %s. Ctrl+Z undoes it."), String(preset.get("name", id))));
	StudioUiFx::show_toast(this, vformat(TTR("Lighting preset %s applied."), String(preset.get("name", id))), StudioUiFx::TOAST_SUCCESS);
	StudioUiFx::play_sfx(StudioUiFx::SFX_BUTTON_CLICK);
}

void StudioScene3DEditor::_preset_save_pressed() {
	if (!scene_open) {
		_set_status(TTR("Open a scene first: a preset is saved from its lighting."));
		return;
	}
	preset_renaming = false;
	preset_name_dialog->set_title(TTR("Save Current as Preset"));
	preset_name_dialog->set_ok_button_text(TTR("Save"));
	preset_name_edit->set_text(String());
	preset_name_dialog->popup_centered(Size2(360, 0) * EDSCALE);
	preset_name_edit->grab_focus();
}

void StudioScene3DEditor::_preset_rename_pressed() {
	const String id = _selected_preset_id();
	if (id.is_empty() || StudioLightingPresets::is_builtin(id)) {
		return;
	}
	preset_renaming = true;
	preset_name_dialog->set_title(TTR("Rename Preset"));
	preset_name_dialog->set_ok_button_text(TTR("Rename"));
	preset_name_edit->set_text(String(StudioLightingPresets::find(id).get("name", id)));
	preset_name_dialog->popup_centered(Size2(360, 0) * EDSCALE);
	preset_name_edit->grab_focus();
	preset_name_edit->select_all();
}

void StudioScene3DEditor::_preset_overwrite_pressed() {
	const String id = _selected_preset_id();
	if (!scene_open || id.is_empty() || StudioLightingPresets::is_builtin(id)) {
		return;
	}
	preset_deleting = false;
	preset_confirm_dialog->set_title(TTR("Overwrite Preset"));
	preset_confirm_dialog->set_ok_button_text(TTR("Overwrite"));
	preset_confirm_dialog->set_text(vformat(TTR("Replace the preset \"%s\" with this scene's current lighting?"), String(StudioLightingPresets::find(id).get("name", id))));
	preset_confirm_dialog->popup_centered();
}

void StudioScene3DEditor::_preset_delete_pressed() {
	const String id = _selected_preset_id();
	if (id.is_empty() || StudioLightingPresets::is_builtin(id)) {
		return;
	}
	preset_deleting = true;
	preset_confirm_dialog->set_title(TTR("Delete Preset"));
	preset_confirm_dialog->set_ok_button_text(TTR("Delete"));
	preset_confirm_dialog->set_text(vformat(TTR("Delete the preset \"%s\"? Scenes that used it keep their lighting."), String(StudioLightingPresets::find(id).get("name", id))));
	preset_confirm_dialog->popup_centered();
}

void StudioScene3DEditor::_preset_name_confirmed() {
	const String name = preset_name_edit->get_text().strip_edges();
	if (name.is_empty()) {
		EditorNode::get_singleton()->show_warning(TTR("Give the preset a name."));
		return;
	}
	String problem;
	Array user = StudioLightingPresets::load_user(&problem);
	if (!problem.is_empty()) {
		// Writing now would replace the unreadable file and lose its presets.
		EditorNode::get_singleton()->show_warning(vformat(TTR("%s\nFix or remove the file, then try again."), problem), TTR("Preset Not Saved"));
		return;
	}
	for (int i = 0; i < user.size(); i++) {
		const Dictionary other = user[i];
		const bool same = preset_renaming && String(other.get("id", "")) == _selected_preset_id();
		if (!same && String(other.get("name", "")).to_lower() == name.to_lower()) {
			EditorNode::get_singleton()->show_warning(vformat(TTR("There's already a preset called \"%s\". Pick another name, or select it and use Overwrite."), name));
			return;
		}
	}
	String select_id;
	if (preset_renaming) {
		select_id = _selected_preset_id();
		for (int i = 0; i < user.size(); i++) {
			Dictionary preset = user[i];
			if (String(preset.get("id", "")) == select_id) {
				preset["name"] = name; // The ID stays, so nothing that names it changes.
			}
		}
	} else {
		if (!scene_open) {
			return;
		}
		select_id = StudioLightingPresets::make_id(name, user);
		user.push_back(StudioLightingPresets::capture(scene, select_id, name));
	}
	const String error = StudioLightingPresets::write_user(user);
	if (!error.is_empty()) {
		EditorNode::get_singleton()->show_warning(error, TTR("Preset Not Saved"));
		return;
	}
	_refresh_presets(select_id);
	_set_status(preset_renaming ? vformat(TTR("Renamed the preset to %s."), name) : vformat(TTR("Saved the lighting preset %s to %s."), name, StudioLightingPresets::PRESETS_PATH));
	StudioUiFx::show_toast(this, preset_renaming ? vformat(TTR("Renamed the preset to %s."), name) : vformat(TTR("Saved the lighting preset %s."), name), StudioUiFx::TOAST_SUCCESS);
	StudioUiFx::play_sfx(StudioUiFx::SFX_SAVE_SUCCESS);
}

void StudioScene3DEditor::_preset_confirm_confirmed() {
	const String id = _selected_preset_id();
	if (id.is_empty() || StudioLightingPresets::is_builtin(id)) {
		return;
	}
	String problem;
	Array user = StudioLightingPresets::load_user(&problem);
	if (!problem.is_empty()) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("%s\nFix or remove the file, then try again."), problem), TTR("Preset Not Changed"));
		return;
	}
	String name = id;
	for (int i = user.size() - 1; i >= 0; i--) {
		const Dictionary preset = user[i];
		if (String(preset.get("id", "")) != id) {
			continue;
		}
		name = preset.get("name", id);
		if (preset_deleting) {
			user.remove_at(i);
		} else if (scene_open) {
			user[i] = StudioLightingPresets::capture(scene, id, name);
		}
	}
	const String error = StudioLightingPresets::write_user(user);
	if (!error.is_empty()) {
		EditorNode::get_singleton()->show_warning(error, TTR("Preset Not Changed"));
		return;
	}
	_refresh_presets(preset_deleting ? String() : id);
	_set_status(preset_deleting ? vformat(TTR("Deleted the lighting preset %s."), name) : vformat(TTR("Overwrote the lighting preset %s with this scene's lighting."), name));
}

void StudioScene3DEditor::_fill_fields() {
	const bool timing = StudioEditTiming::enabled() && !drag_active;
	uint64_t ticks[7] = {};
	const auto stamp = [&](int p_at) {
		if (timing) {
			ticks[p_at] = StudioEditTiming::now();
		}
	};
	stamp(0);
	updating = true;
	const int cls = _selected_class();
	inspector->set_visible(scene_open);
	const String headings[] = { TTR("Prop"), TTR("Sprite"), TTR("NPC"), TTR("Player Spawn"), TTR("Trigger"), TTR("Sun"), TTR("Omni Light"), TTR("Spot Light"), TTR("Camera Angle Marker"), TTR("Scene Camera"), TTR("Crowd Zone"), TTR("Tile"), String(), TTR("Reflection Probe"), TTR("Decal"), TTR("Vegetation Scatter"), TTR("Terrain") };
	static_assert(sizeof(headings) / sizeof(headings[0]) == CLS_TERRAIN + 1, "One heading per ItemClass.");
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
		const bool media_field = (spec.classes & CLS_BIT(CLS_MEDIA_SPRITE)) != 0;
		const bool show = scene_open && (!is_item || (cls >= 0 && (media_field ? (cls == CLS_SPRITE && is_sprite_media(_selected())) : (spec.classes & CLS_BIT(cls)) != 0)));
		field.label->set_visible(show);
		field.row->set_visible(show);
		if (!show) {
			continue;
		}
		const Dictionary info = _target_dict(Target(spec.target));
		Variant value = info.get(spec.key, Variant());
		if (value.get_type() == Variant::NIL && is_item && cls == CLS_PROP && spec.type == F_NUMBER && StudioPropBuilder::get_physics_keys().has(spec.key)) {
			value = StudioPropBuilder::resolve_physics(object_prop(info))[spec.key]; // Not overridden: the prop's value.
		}
		if (value.get_type() == Variant::NIL && is_item && spec.classes == MASK_SPRITES) {
			// Not set on the object: what the character's "sprite3d" block or the default gives it.
			value = sprite_settings(info, character_record(info)).get(spec.key, Variant());
		}
		if (String(spec.key) == "ground_offset_px") {
			field.row->set_tooltip_text(TTR("Texture pixels the art moves down. Positive sinks it (to close transparent padding under the feet); negative raises it."));
		}
		if (spec.target == T_SCENE && String(spec.key).begins_with("camera_bounds_")) {
			const Dictionary bounds = info.get("camera_bounds", Dictionary());
			const String key = spec.key;
			value = key == "camera_bounds_on" ? Variant(info.has("camera_bounds")) : bounds.get(key == "camera_bounds_min" ? "min" : "max", Array());
		}
		if (is_item && String(spec.key) == "ground_snap") {
			value = value.get_type() == Variant::NIL ? String() : String(value.booleanize() ? "true" : "false");
		}
		if (is_item && String(spec.key) == "target_door") {
			field.row->set_tooltip_text(StudioWalkCheck::door_status(scene, info));
		}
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
			case F_VEC2: {
				const Array pair = value.get_type() == Variant::ARRAY ? Array(value) : Array();
				for (int axis = 0; axis < 2; axis++) {
					const double unset = String(spec.key).begins_with("camera_bounds_") ? 0.0 : 1.0;
					static_cast<SpinBox *>(field.widgets[axis])->set_value_no_signal(axis < pair.size() ? double(pair[axis]) : unset);
				}
			} break;
		}
	}
	_update_prop_tools();
	tile_tools->set_visible(scene_open && cls == CLS_TILE);
	apply_tile_button->set_disabled(_is_locked(sel_type, sel_index));
	// A locked item's fields are read-only.
	const bool locked = _is_locked(sel_type, sel_index);
	for (int i = 0; i < FIELD_COUNT; i++) {
		if (FIELD_ROWS[i].target == T_ITEM) {
			_set_inputs_enabled(field_widgets[i].row, !locked);
		}
	}
	if (locked) {
		item_heading->set_text(item_heading->get_text() + "  [Locked]");
	}
	_update_preset_buttons(); // Apply and Overwrite need an open scene.
	stamp(1);
	environment_panel->show_target(scene_open ? scene : Dictionary());
	stamp(2);
	item_panel->show_target(_selected(), locked);
	stamp(3);
	wind_panel->show_target(scene_open ? scene : Dictionary());
	stamp(4);
	scatter_panel->show_target(_selected(), locked);
	stamp(5);
	terrain_panel->show_target(_selected(), locked);
	stamp(6);
	updating = false;
	if (timing) {
		const auto ms = [&](int p_from, int p_to) { return (ticks[p_to] - ticks[p_from]) / 1000.0; };
		print_line(vformat("[shika-timing] _fill_fields %.2f ms (rows=%.2f env=%.2f item=%.2f wind=%.2f scatter=%.2f terrain=%.2f)", ms(0, 6), ms(0, 1), ms(1, 2), ms(2, 3), ms(3, 4), ms(4, 5), ms(5, 6)));
	}
}

void StudioScene3DEditor::_write_field(int p_index, const Variant &p_value, int p_axis) {
	if (updating || !scene_open) {
		return;
	}
	const StudioScene3DFieldRow &spec = FIELD_ROWS[p_index];
	if (_target_dict(Target(spec.target)).is_empty() || (spec.target == T_ITEM && _is_locked(sel_type, sel_index))) {
		return;
	}
	_push_undo(vformat("field_%d_%d", p_index, p_axis));
	if (spec.target == T_FLOOR && !scene.has("floor_texture")) {
		scene["floor_texture"] = StudioTiles::default_floor_texture(); // Only files that use it keep it.
	}
	Dictionary info = _target_dict(Target(spec.target));
	if (spec.target == T_FLOOR && String(spec.key) == "texture_path") {
		info["tileset_id"] = "";
		Array whole; // A hand-picked image repeats whole.
		whole.resize(4);
		whole.fill(0);
		info["uv_rect"] = whole;
	}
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
	} else if (spec.target == T_SCENE && String(spec.key).begins_with("camera_bounds_")) {
		const String key = spec.key;
		if (key == "camera_bounds_on" && !bool(p_value)) {
			info.erase("camera_bounds");
		} else {
			// A new box starts as the walk bounds.
			const AABB walk = StudioWalkCheck::walk_bounds(info);
			Dictionary bounds = info.get("camera_bounds", Dictionary());
			const char *names[2] = { "min", "max" };
			const Vector3 corners[2] = { walk.position, walk.get_end() };
			for (int i = 0; i < 2; i++) {
				Array corner = Array(bounds.get(names[i], Array())).duplicate();
				if (corner.size() != 2) {
					corner.resize(2);
					corner[0] = Math::snapped(double(corners[i].x), 0.1);
					corner[1] = Math::snapped(double(corners[i].z), 0.1);
				}
				if (p_axis >= 0 && key == String("camera_bounds_") + names[i]) {
					corner[p_axis] = p_value;
				}
				bounds[names[i]] = corner;
			}
			info["camera_bounds"] = bounds;
		}
	} else if (spec.target == T_ITEM && (String(spec.key) == "facing" || String(spec.key) == "arrival_facing" || String(spec.key) == "ground_snap") && String(p_value).is_empty()) {
		info.erase(spec.key);
	} else if (spec.target == T_ITEM && String(spec.key) == "ground_snap") {
		info[spec.key] = String(p_value) == "true";
	} else if (String(spec.key) == "condition_switch" && String(p_value).is_empty()) {
		info.erase("condition_switch");
		info.erase("condition_state");
	} else if (String(spec.key).begins_with("atmo_") && double(p_value) <= 0) {
		info.erase(spec.key);
	} else if (String(spec.key) == "physics_mode" && String(p_value).is_empty()) {
		// Use Prop: every physics override goes, so the placed prop follows its prop file again.
		for (const String &physics_key : StudioPropBuilder::get_physics_keys()) {
			info.erase(physics_key);
		}
	} else if (spec.type == F_VEC3) {
		Vector3 v = get_vec3(info, spec.key, String(spec.key) == "scale" ? Vector3(1, 1, 1) : Vector3());
		v[p_axis] = p_value;
		set_vec3(info, spec.key, v);
	} else if (spec.type == F_VEC2) {
		const Variant current = info.get(spec.key, Variant());
		Array pair = current.get_type() == Variant::ARRAY ? Array(current).duplicate() : Array();
		pair.resize(2);
		for (int axis = 0; axis < 2; axis++) {
			if (axis == p_axis) {
				pair[axis] = p_value;
			} else if (pair[axis].get_type() == Variant::NIL) {
				pair[axis] = 1.0;
			}
		}
		info[spec.key] = pair;
		bounds_cache.clear();
	} else if (spec.type == F_INT) {
		info[spec.key] = int(double(p_value));
	} else {
		info[spec.key] = p_value;
	}
	const String key = spec.key;
	editing_field = p_index; // _fill_fields() leaves this field's text (and caret) alone.
	static const char *DATA_ONLY_KEYS[] = { "title", "music", "name", "id", "event_id", "attach_to", "door_id", "target_door", "target_scene", "display_name", "passable", "pool", "density", "behavior", "locked", "locked_message", "transition_video", "condition_switch", "condition_state", "mood_preset", "atmo_blur", "atmo_heat", "atmo_grain", "arrival_facing", "ground_snap", "walk_slide", "camera_bounds_on", "camera_bounds_min", "camera_bounds_max" };
	bool data_only = false;
	for (const char *data_key : DATA_ONLY_KEYS) {
		data_only = data_only || key == data_key;
	}
	if (data_only) {
		// Text that doesn't change what the viewport shows: no world rebuild on every keystroke.
		_sync_start();
		_set_dirty(true);
		_refresh_walk_overlay();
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
	const bool locked = _is_locked(sel_type, sel_index);
	edit_parts_button->set_disabled(locked || (!prop_id.is_empty() && !json)); // A .glb has no parts.
	save_reusable_button->set_disabled(locked || !has_inline_prop(object));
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
	if (index < 0 || _is_locked(SEL_OBJECT, index)) {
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
				_refresh_presets(_selected_preset_id()); // The other 3D view may have changed them.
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

	// FL Studio-style sub-windows (studio_dock_window.h): the Area Browser, Scene Hierarchy, 3D Viewport,
	// Selected Object Inspector, Scene Settings and Environment & Lighting float and snap to each other.
	dock_canvas = memnew(StudioDockCanvas);
	dock_canvas->set_page_id("side_scroll"); // set_area_folder() renames it to "maps" for the Maps tab.
	add_child(dock_canvas);

	VBoxContainer *browser = memnew(VBoxContainer);
	browser->set_custom_minimum_size(Size2(0, 150) * EDSCALE);
	dock_canvas->add_window("area_browser", TTR("Area Browser"), StudioUI::frame(browser), Rect2(0, 0, 0.2, 0.4), Size2(170, 150));
	list_heading = memnew(Label);
	list_heading->set_text(TTRC("3D Scenes"));
	browser->add_child(list_heading);
	area_tree = memnew(StudioFolderTree);
	area_tree->set_v_size_flags(SIZE_EXPAND_FILL);
	area_tree->set_tooltip_text(TTRC("Ctrl+Click or Shift+Click selects several; drag them onto a folder."));
	area_tree->add_menu_item(AREA_RENAME, TTRC("Rename..."), SNAME("Rename"), false, true);
	area_tree->add_menu_item(AREA_SET_START, TTRC("Set as Starting Spawn"), SNAME("PlayStart"), false, true);
	area_tree->set_delete_confirmation(false); // StudioAreaActions asks, with the incoming door count.
	area_tree->connect("duplicate_requested", callable_mp(this, &StudioScene3DEditor::_area_request).bind(int(AREA_DUPLICATE)));
	area_tree->connect("delete_requested", callable_mp(this, &StudioScene3DEditor::_area_request).bind(int(AREA_DELETE)));
	area_tree->connect("entry_selected", callable_mp(this, &StudioScene3DEditor::_scene_list_selected));
	area_tree->connect("move_requested", callable_mp(this, &StudioScene3DEditor::_move_areas));
	area_tree->connect("menu_action", callable_mp(this, &StudioScene3DEditor::_area_menu_action));
	area_tree->set_list_key("story");
	browser->add_child(area_tree);
	area_actions = memnew(StudioAreaActions);
	add_child(area_actions);
	area_actions->setup(TTR("scene"), callable_mp(this, &StudioScene3DEditor::_is_area_unsaved), callable_mp(this, &StudioScene3DEditor::_area_action_done));
	HFlowContainer *scene_buttons = memnew(HFlowContainer);
	browser->add_child(scene_buttons);
	new_area_button = _tool_button(TTRC("New"), TTRC("Make a new 3D scene."));
	new_area_button->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEditor::_new_pressed));
	scene_buttons->add_child(new_area_button);
	convert_button = _tool_button(TTRC("Convert 2D..."), TTRC("Makes a new 3D scene from a 2D one. The 2D scene is left as it is."));
	convert_button->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEditor::_convert_pressed));
	scene_buttons->add_child(convert_button);
	rename_area_button = _tool_button(TTRC("Rename..."), TTRC("Change the selected file's ID."));
	rename_area_button->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEditor::_area_button_pressed).bind(int(AREA_RENAME)));
	scene_buttons->add_child(rename_area_button);
	duplicate_area_button = _tool_button(TTRC("Duplicate"), TTRC("Copy the selected files, with new Door IDs."));
	duplicate_area_button->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEditor::_area_button_pressed).bind(int(AREA_DUPLICATE)));
	scene_buttons->add_child(duplicate_area_button);
	delete_area_button = _tool_button(TTRC("Delete..."), TTRC("Move the selected files to the system trash."));
	StudioUI::style_delete_button(delete_area_button);
	delete_area_button->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEditor::_area_button_pressed).bind(int(AREA_DELETE)));
	scene_buttons->add_child(delete_area_button);

	VBoxContainer *hierarchy = memnew(VBoxContainer);
	hierarchy->set_v_size_flags(SIZE_EXPAND_FILL);
	dock_canvas->add_window("hierarchy", TTR("Scene Hierarchy"), StudioUI::frame(hierarchy), Rect2(0, 0.4, 0.2, 0.6), Size2(170, 120));
	Label *hierarchy_heading = memnew(Label);
	hierarchy_heading->set_text(TTRC("Scene Hierarchy"));
	hierarchy->add_child(hierarchy_heading);
	item_tree = memnew(Tree);
	item_tree->set_hide_root(true);
	item_tree->set_select_mode(Tree::SELECT_MULTI);
	item_tree->set_v_size_flags(SIZE_EXPAND_FILL);
	item_tree->set_tooltip_text(TTRC("Ctrl+Click or Shift+Click selects several; drag items onto a folder (or off it). Right-click for folders and more."));
	item_tree->set_drag_forwarding(callable_mp(this, &StudioScene3DEditor::_tree_get_drag_data), callable_mp(this, &StudioScene3DEditor::_tree_can_drop_data), callable_mp(this, &StudioScene3DEditor::_tree_drop_data));
	item_tree->connect("item_collapsed", callable_mp(this, &StudioScene3DEditor::_tree_item_collapsed));
	item_tree->connect("multi_selected", callable_mp(this, &StudioScene3DEditor::_tree_multi_selected));
	item_tree->set_allow_rmb_select(true);
	item_tree->connect("item_mouse_selected", callable_mp(this, &StudioScene3DEditor::_tree_menu_requested));
	item_tree->connect("empty_clicked", callable_mp(this, &StudioScene3DEditor::_tree_menu_requested));
	hierarchy->add_child(item_tree);

	// Center: the toolbar, the viewport, the status line.
	VBoxContainer *center = memnew(VBoxContainer);
	center->set_h_size_flags(SIZE_EXPAND_FILL);
	center->set_stretch_ratio(1.0);
	viewport_window = dock_canvas->add_window("viewport", TTR("3D Viewport"), StudioUI::frame(center), Rect2(0.2, 0, 0.5, 1), Size2(300, 260));
	HFlowContainer *toolbar = memnew(HFlowContainer);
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

	walk_view_button = memnew(MenuButton);
	walk_view_button->set_text(TTRC("Walk View"));
	walk_view_button->set_tooltip_text(TTRC("Show where the player can walk, doors and triggers, bounds and facing. All off by default."));
	PopupMenu *walk_popup = walk_view_button->get_popup();
	walk_popup->add_check_item(TTRC("Walkable / Blocked"), StudioWalkCheck::OVERLAY_WALKABLE);
	walk_popup->add_check_item(TTRC("Triggers and Door Links"), StudioWalkCheck::OVERLAY_TRIGGERS);
	walk_popup->add_check_item(TTRC("Walk Bounds"), StudioWalkCheck::OVERLAY_BOUNDS);
	walk_popup->add_check_item(TTRC("Camera Bounds"), StudioWalkCheck::OVERLAY_CAMERA_BOUNDS);
	walk_popup->add_check_item(TTRC("Facing Arrows"), StudioWalkCheck::OVERLAY_FACING);
	walk_popup->set_hide_on_checkable_item_selection(false);
	walk_popup->connect("id_pressed", callable_mp(this, &StudioScene3DEditor::_walk_view_toggled));
	toolbar->add_child(walk_view_button);
	toolbar->add_child(memnew(VSeparator));

	Ref<ButtonGroup> gizmo_group;
	gizmo_group.instantiate();
	// By StudioGizmo3D::Mode (Move, Scale, Rotate, Select); shown Select first.
	const char *mode_labels[4] = { TTRC("Move (E)"), TTRC("Scale (T)"), TTRC("Rotate (R)"), TTRC("Select (V)") };
	const char *mode_tooltips[4] = { TTRC("Move: drag an axis handle. E (M also works)."), TTRC("Scale: drag an axis handle; hold Shift to scale X, Y and Z together, Alt to scale from the centre. T."), TTRC("Rotate: drag a ring. R."), TTRC("Select: click and box-select without a gizmo. V.") };
	const int mode_order[4] = { StudioGizmo3D::MODE_SELECT, StudioGizmo3D::MODE_MOVE, StudioGizmo3D::MODE_SCALE, StudioGizmo3D::MODE_ROTATE };
	for (const int i : mode_order) {
		mode_buttons[i] = _tool_button(mode_labels[i], mode_tooltips[i]);
		mode_buttons[i]->set_toggle_mode(true);
		mode_buttons[i]->set_button_group(gizmo_group);
		mode_buttons[i]->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEditor::_set_gizmo_mode).bind(i));
		toolbar->add_child(mode_buttons[i]);
	}
	mode_buttons[StudioGizmo3D::MODE_MOVE]->set_pressed_no_signal(true);
	toolbar->add_child(memnew(VSeparator));

	grid_snap = memnew(StudioSnapChoice);
	grid_snap->setup(GRID_SNAP_VALUES, GRID_SNAP_COUNT, 0.01, 100.0, 0.01, " m", 2.0, TTR("Grid snap in metres."));
	grid_snap->load("scene_grid", 1);
	toolbar->add_child(grid_snap);
	rotation_snap = memnew(StudioSnapChoice);
	rotation_snap->setup(ANGLE_SNAP_VALUES, ANGLE_SNAP_COUNT, 0.5, 180.0, 0.5, String::utf8("°"), 30.0, TTR("Rotation snap."));
	rotation_snap->load("scene_rotation", 0);
	toolbar->add_child(rotation_snap);
	toolbar->add_child(memnew(VSeparator));

	tile_stamp_button = _tool_button(TTRC("Tile Stamp"), TTRC("Paint tiles from the Tileset Palette: click or drag, Ctrl+drag erases, Esc stops."));
	tile_stamp_button->set_toggle_mode(true);
	tile_stamp_button->connect(SceneStringName(toggled), callable_mp(this, &StudioScene3DEditor::_stamp_toggled));
	toolbar->add_child(tile_stamp_button);
	lock_tiles_button = _tool_button(TTRC("Lock Tiles"), TTRC("Viewport clicks pass through placed tiles."));
	lock_tiles_button->set_toggle_mode(true);
	lock_tiles_button->set_pressed_no_signal(EditorSettings::get_singleton() ? bool(EditorSettings::get_singleton()->get_project_metadata("studio_scene3d", "lock_tiles", true)) : true);
	lock_tiles_button->connect(SceneStringName(toggled), callable_mp(this, &StudioScene3DEditor::_lock_tiles_toggled));
	toolbar->add_child(lock_tiles_button);
	_update_lock_tiles_button();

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
	viewport_host->set_custom_minimum_size(Size2(240, 200) * EDSCALE);
	viewport_host->connect("resized", callable_mp(this, &StudioScene3DEditor::_update_aspect));
	center->add_child(viewport_host);
	aspect = memnew(AspectRatioContainer);
	aspect->set_stretch_mode(AspectRatioContainer::STRETCH_FIT);
	viewport_host->add_child(aspect);
	aspect->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
	viewport = memnew(StudioPropViewport);
	viewport->set_default_sun_enabled(false); // Scenes bring their own lights.
	viewport->set_tooltip_text(TTRC("Click to select (Shift+click adds), drag on empty space to box-select. Hold the right button and use W A S D, Q / E and Shift to fly; right-click for the Add menu. G frames the selection, F toggles viewport fullscreen, ` toggles outlines."));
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

	// Right: the selected item first, then the collapsed Scene Settings and Environment & Lighting.
	ScrollContainer *scroll = memnew(ScrollContainer);
	scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_AUTO);
	PanelContainer *inspector_frame = StudioUI::frame(scroll);
	inspector_frame->set_h_size_flags(SIZE_EXPAND_FILL);
	inspector_frame->set_stretch_ratio(0.32);
	inspector_frame->set_custom_minimum_size(Size2(220, 0) * EDSCALE);
	dock_canvas->add_window("inspector", TTR("Selected Object Inspector"), inspector_frame, Rect2(0.7, 0, 0.3, 0.4), Size2(220, 140));
	VBoxContainer *inspector_box = memnew(VBoxContainer);
	inspector_box->set_h_size_flags(SIZE_EXPAND_FILL);
	scroll->add_child(inspector_box);
	inspector = inspector_box;

	item_heading = memnew(Label);
	inspector_box->add_child(item_heading);
	item_grid = memnew(GridContainer);
	item_grid->set_columns(2);
	inspector_box->add_child(StudioUI::frame(item_grid));
	item_panel = memnew(StudioScene3DEnvPanel(StudioScene3DEnvPanel::ITEM));
	item_panel->set_callbacks(callable_mp(this, &StudioScene3DEditor::_push_undo), callable_mp(this, &StudioScene3DEditor::_panel_changed));
	inspector_box->add_child(item_panel);
	scatter_panel = memnew(StudioScene3DFoliagePanel(StudioScene3DFoliagePanel::ITEM));
	scatter_panel->set_callbacks(callable_mp(this, &StudioScene3DEditor::_push_undo), callable_mp(this, &StudioScene3DEditor::_panel_changed));
	inspector_box->add_child(scatter_panel);
	terrain_panel = memnew(StudioScene3DTerrainPanel);
	terrain_panel->set_callbacks(callable_mp(this, &StudioScene3DEditor::_push_undo), callable_mp(this, &StudioScene3DEditor::_panel_changed));
	inspector_box->add_child(terrain_panel);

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

	// Under a selected tile.
	VBoxContainer *tile_box = memnew(VBoxContainer);
	tile_tools = tile_box;
	inspector_box->add_child(tile_box);
	apply_tile_button = _tool_button(TTRC("Apply Palette Tile"), TTRC("Give the selected tiles the region and settings picked in the Tileset Palette."));
	apply_tile_button->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEditor::_apply_tile_pressed));
	tile_box->add_child(apply_tile_button);
	tile_box->hide();

	palette_fold_button = memnew(Button);
	palette_fold_button->set_toggle_mode(true);
	palette_fold_button->set_flat(true);
	palette_fold_button->set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
	palette_fold_button->connect(SceneStringName(toggled), callable_mp(this, &StudioScene3DEditor::_fold_toggled).bind(2));
	inspector_box->add_child(palette_fold_button);
	tile_palette = memnew(StudioTilePalette);
	palette_frame = StudioUI::frame(tile_palette);
	inspector_box->add_child(palette_frame);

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
	VBoxContainer *scene_box = memnew(VBoxContainer); // The window replaces the fold button.
	scene_box->add_child(scene_fold_button);
	scene_fold_button->set_visible(false);
	scene_grid = memnew(GridContainer);
	scene_grid->set_columns(2);
	scene_frame = StudioUI::frame(scene_grid);
	scene_box->add_child(scene_frame);
	dock_canvas->add_window("scene_settings", TTR("Scene Settings"), scene_box, Rect2(0.7, 0.4, 0.3, 0.25), Size2(220, 100));

	environment_fold_button = memnew(Button);
	environment_fold_button->set_toggle_mode(true);
	environment_fold_button->set_flat(true);
	environment_fold_button->set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
	environment_fold_button->connect(SceneStringName(toggled), callable_mp(this, &StudioScene3DEditor::_fold_toggled).bind(1));
	VBoxContainer *environment_box = memnew(VBoxContainer);
	environment_box->add_child(environment_fold_button);
	environment_fold_button->set_visible(false);
	environment_grid = memnew(GridContainer);
	environment_grid->set_columns(2);
	environment_panel = memnew(StudioScene3DEnvPanel(StudioScene3DEnvPanel::ENVIRONMENT));
	environment_panel->set_callbacks(callable_mp(this, &StudioScene3DEditor::_push_undo), callable_mp(this, &StudioScene3DEditor::_panel_changed));
	VBoxContainer *environment_body = memnew(VBoxContainer);
	environment_body->add_child(environment_grid);
	environment_body->add_child(environment_panel);
	wind_panel = memnew(StudioScene3DFoliagePanel(StudioScene3DFoliagePanel::WIND));
	wind_panel->set_callbacks(callable_mp(this, &StudioScene3DEditor::_push_undo), callable_mp(this, &StudioScene3DEditor::_wind_changed), callable_mp(this, &StudioScene3DEditor::_set_preview_wind));
	environment_body->add_child(wind_panel);
	environment_frame = StudioUI::frame(environment_body);
	environment_box->add_child(environment_frame);
	dock_canvas->add_window("environment", TTR("Environment & Lighting"), environment_box, Rect2(0.7, 0.65, 0.3, 0.35), Size2(220, 100));

	_build_preset_bar(); // First rows of Environment & Lighting.
	for (int i = 0; i < FIELD_COUNT; i++) {
		const int target = FIELD_ROWS[i].target;
		_build_field(target == T_SCENE || target == T_FLOOR ? scene_grid : (target == T_ITEM ? item_grid : environment_grid), i);
	}
	// Milestone 3 QoL: frame the scene camera on the Player Spawn, keeping its rotation, fov and distance.
	scene_grid->add_child(memnew(Control));
	Button *center_button = _tool_button(TTRC("Center Camera on Player"), TTRC("Move the scene camera so the Player Spawn is in the middle of its view, keeping its rotation, FOV and viewing distance."));
	center_button->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEditor::_center_camera_on_player));
	scene_grid->add_child(center_button);
	scene_grid->add_child(memnew(Control));
	Button *floor_tile_button = _tool_button(TTRC("Use Palette Tile as Floor"), TTRC("Repeat the region picked in the Tileset Palette across the ground at the floor height."));
	floor_tile_button->connect(SceneStringName(pressed), callable_mp(this, &StudioScene3DEditor::_floor_from_palette_pressed));
	scene_grid->add_child(floor_tile_button);
	event_picker = memnew(StudioEventPicker);
	add_child(event_picker);
	_fold_toggled(true, 0); // Scene Settings and Environment & Lighting have their own windows.
	_fold_toggled(true, 1);
	_fold_toggled(false, 2); // The Tileset Palette stays folded in the inspector.

	rename_dialog = memnew(ConfirmationDialog);
	rename_dialog->set_title(TTRC("Rename"));
	rename_dialog->set_ok_button_text(TTRC("Rename"));
	rename_edit = memnew(LineEdit);
	rename_dialog->add_child(rename_edit);
	rename_dialog->register_text_enter(rename_edit);
	rename_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioScene3DEditor::_rename_confirmed));
	add_child(rename_dialog);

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
	set_process_input(true);
}

// ---------------------------------------------------------------------------------------------
// Files changed outside the editor.

bool StudioScene3DEditor::_changed_on_disk(const String &p_path) const {
	// A new file (nothing recorded) or a deleted one can't lose anybody's work.
	return !disk_md5.is_empty() && FileAccess::exists(p_path) && FileAccess::get_md5(p_path) != disk_md5;
}

void StudioScene3DEditor::_show_conflict() {
	if (!conflict_dialog) {
		conflict_dialog = memnew(ConfirmationDialog);
		conflict_dialog->set_ok_button_text(TTR("Overwrite"));
		conflict_dialog->add_button(TTR("Reload from Disk"), false, "reload");
		conflict_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioScene3DEditor::_conflict_overwrite));
		conflict_dialog->connect("custom_action", callable_mp(this, &StudioScene3DEditor::_conflict_action));
		add_child(conflict_dialog);
	}
	conflict_dialog->set_text(vformat(TTR("%s changed on disk since it was opened.\n\nOverwrite it with this editor's version, or reload it (your edits stay on the undo stack)?"), loaded_path.get_file()));
	conflict_dialog->popup_centered();
}

void StudioScene3DEditor::_conflict_overwrite() {
	disk_md5 = FileAccess::get_md5(loaded_path);
	_save();
}

void StudioScene3DEditor::_conflict_action(const String &p_action) {
	if (p_action == "reload") {
		conflict_dialog->hide();
		reload_live("take_disk", false);
	}
}

void StudioScene3DEditor::refresh_world() {
	if (scene_open) {
		bounds_cache.clear();
		_rebuild_world();
	}
}

void StudioScene3DEditor::ai_test_edit() {
	if (scene_open) {
		_push_undo();
		scene["ai_test_edit"] = true;
		_set_dirty(true);
	}
}

Dictionary StudioScene3DEditor::reload_live(const String &p_mode, bool p_dry_run) {
	Dictionary result;
	result["ok"] = true;
	result["path"] = loaded_path;
	result["dirty"] = dirty;
	if (!scene_open) {
		result["status"] = "not_open";
		return result;
	}
	if (!_changed_on_disk(loaded_path)) {
		result["status"] = "unchanged";
		return result;
	}
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(FileAccess::get_file_as_string(loaded_path)) != OK || json->get_data().get_type() != Variant::DICTIONARY || !is_3d(json->get_data())) {
		result["ok"] = false;
		result["code"] = "INVALID_FILE";
		result["error"] = vformat("%s on disk isn't a readable 3D area; nothing was changed.", loaded_path);
		return result;
	}
	const Dictionary incoming = normalize(json->get_data());

	// What differs, by object and light ID.
	PackedStringArray added;
	PackedStringArray removed;
	PackedStringArray modified;
	for (const String &key : String("objects,lights").split(",")) {
		Dictionary mine;
		const Array current = scene.get(key, Array());
		for (int i = 0; i < current.size(); i++) {
			mine[Dictionary(current[i]).get("id", String())] = current[i];
		}
		const Array theirs = incoming.get(key, Array());
		for (int i = 0; i < theirs.size(); i++) {
			const String id = Dictionary(theirs[i]).get("id", String());
			if (!mine.has(id)) {
				added.push_back(id);
			} else if (Variant(mine[id]) != theirs[i]) {
				modified.push_back(id);
			}
			mine.erase(id);
		}
		const Array gone = mine.keys();
		for (const Variant &id : gone) {
			removed.push_back(id);
		}
	}
	Dictionary changed;
	changed["added"] = added;
	changed["removed"] = removed;
	changed["modified"] = modified;
	result["changed"] = changed;

	if (p_mode == "keep_mine") {
		if (!p_dry_run) {
			disk_md5 = FileAccess::get_md5(loaded_path);
		}
		result["status"] = "kept_mine";
		return result;
	}
	if (p_mode == "safe" && dirty) {
		PackedStringArray options;
		options.push_back("take_disk");
		options.push_back("keep_mine");
		result["ok"] = false;
		result["code"] = "CONFLICT";
		result["error"] = vformat("%s changed on disk and has unsaved edits in the editor; nothing was changed.", loaded_path);
		result["options"] = options;
		return result;
	}
	if (p_dry_run) {
		result["status"] = "would_reload";
		return result;
	}

	// Remember the selection by ID: indices may move.
	Vector<Vector2i> types;
	PackedStringArray ids;
	for (const Vector2i &entry : selection) {
		types.push_back(entry);
		ids.push_back(_item(SelectionType(entry.x), entry.y).get("id", String()));
	}
	undo_stack.push_back(scene.duplicate(true)); // Undo brings the editor's version back.
	if (undo_stack.size() > UNDO_LIMIT_3D) {
		undo_stack.remove_at(0);
	}
	redo_stack.clear();
	last_undo_key = String();
	scene = incoming;
	selection.clear();
	for (int i = 0; i < types.size(); i++) {
		const SelectionType type = SelectionType(types[i].x);
		if (type == SEL_CAMERA) {
			selection.push_back(types[i]);
			continue;
		}
		const Array list = type == SEL_OBJECT ? _array("objects") : (type == SEL_LIGHT ? _array("lights") : Array(_camera().get("markers", Array())));
		for (int j = 0; j < list.size(); j++) {
			if (String(Dictionary(list[j]).get("id", String())) == ids[i]) {
				selection.push_back(Vector2i(type, j));
				break;
			}
		}
	}
	_validate_selection();
	disk_md5 = FileAccess::get_md5(loaded_path);
	_set_dirty(false);
	bounds_cache.clear();
	_load_choice_lists();
	_rebuild_tree();
	_fill_fields();
	_rebuild_world(); // The viewport camera stays where it is.
	_update_undo_buttons();
	_set_status(vformat(TTR("Reloaded %s from disk."), loaded_path));
	result["status"] = "reloaded";
	result["dirty"] = false;
	result["selected"] = selection.size();
	return result;
}
