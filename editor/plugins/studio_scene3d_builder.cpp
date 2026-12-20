#include "studio_scene3d_builder.h"

#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/io/json.h"
#include "core/math/math_funcs.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "editor/plugins/studio_foliage.h"
#include "editor/plugins/studio_god_rays.h"
#include "editor/plugins/studio_prop_builder.h"
#include "editor/plugins/studio_prop_shapes.h"
#include "editor/plugins/studio_sprite_media.h"
#include "editor/plugins/studio_sprite_outline.h"
#include "editor/plugins/studio_terrain.h"
#include "editor/plugins/studio_tiles_3d.h"
#include "editor/plugins/studio_weather_3d.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/decal.h"
#include "scene/3d/light_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/multimesh_instance_3d.h"
#include "scene/3d/physics/area_3d.h"
#include "scene/3d/physics/collision_shape_3d.h"
#include "scene/3d/physics/rigid_body_3d.h"
#include "scene/3d/physics/static_body_3d.h"
#include "scene/3d/reflection_probe.h"
#include "scene/3d/sprite_3d.h"
#include "scene/3d/world_environment.h"
#include "scene/resources/3d/box_shape_3d.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "scene/resources/3d/sky_material.h"
#include "scene/resources/gradient_texture.h"
#include "scene/resources/sky.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/immediate_mesh.h"
#include "scene/resources/material.h"
#include "scene/resources/multimesh.h"
#include "core/io/resource_loader.h"

static constexpr double SPRITE_PIXEL_SIZE = 0.01;
static constexpr int PLACEHOLDER_WIDTH = 100;
static constexpr int PLACEHOLDER_HEIGHT = 180;

Vector3 StudioScene3D::get_vec3(const Dictionary &p_dict, const String &p_key, const Vector3 &p_default) {
	const Variant value = p_dict.get(p_key, Variant());
	if (value.get_type() == Variant::ARRAY) {
		const Array array = value;
		if (array.size() >= 3) {
			return Vector3(double(array[0]), double(array[1]), double(array[2]));
		}
	}
	return p_default;
}

void StudioScene3D::set_vec3(Dictionary &r_dict, const String &p_key, const Vector3 &p_value) {
	Array array;
	array.push_back(Math::snapped(p_value.x, 0.0001));
	array.push_back(Math::snapped(p_value.y, 0.0001));
	array.push_back(Math::snapped(p_value.z, 0.0001));
	r_dict[p_key] = array;
}

static Array _vec_array(const Vector3 &p_value) {
	Array array;
	array.push_back(p_value.x);
	array.push_back(p_value.y);
	array.push_back(p_value.z);
	return array;
}

static Basis _euler_basis(const Vector3 &p_degrees) {
	return Basis::from_euler(Vector3(Math::deg_to_rad(p_degrees.x), Math::deg_to_rad(p_degrees.y), Math::deg_to_rad(p_degrees.z)));
}

bool StudioScene3D::is_box_kind(const String &p_kind) {
	return p_kind == "trigger_3d" || p_kind == "crowd_zone_3d" || p_kind == "reflection_probe" || p_kind == "decal_3d" || p_kind == "scatter_3d";
}

bool StudioScene3D::has_inline_prop(const Dictionary &p_object) {
	if (!String(p_object.get("prop_id", "")).is_empty()) {
		return false;
	}
	const Variant prop = p_object.get("prop", Variant());
	return prop.get_type() == Variant::DICTIONARY && Dictionary(prop).get("parts", Variant()).get_type() == Variant::ARRAY;
}

bool StudioScene3D::is_sprite_media(const Dictionary &p_object) {
	return String(p_object.get("kind", "")) == "sprite_2d" && String(p_object.get("media_type", "")) == "sprite";
}

void StudioScene3D::apply_sprite_media_defaults(Dictionary &r_object) {
	r_object["media_type"] = "sprite";
	r_object["media_hframes"] = 4;
	r_object["media_vframes"] = 1;
	r_object["media_frames"] = ""; // Every cell.
	r_object["media_fps"] = 8;
	r_object["media_loop"] = true;
}

Vector<int> StudioScene3D::sprite_media_cells(const Dictionary &p_object) {
	const int total = MAX(int(p_object.get("media_hframes", 1)), 1) * MAX(int(p_object.get("media_vframes", 1)), 1);
	Vector<int> cells;
	const PackedStringArray parts = String(p_object.get("media_frames", "")).split(",", false);
	for (const String &raw : parts) {
		const String part = raw.strip_edges();
		const int dash = part.find_char('-', 1); // A leading "-" is no range.
		if (dash > 0) {
			const int from = CLAMP(part.substr(0, dash).strip_edges().to_int(), 0, total - 1);
			const int to = CLAMP(part.substr(dash + 1).strip_edges().to_int(), 0, total - 1);
			for (int cell = from; from <= to ? cell <= to : cell >= to; cell += from <= to ? 1 : -1) {
				cells.push_back(cell);
			}
		} else if (part.is_valid_int()) {
			cells.push_back(CLAMP(part.to_int(), 0, total - 1));
		}
	}
	if (cells.is_empty()) {
		for (int cell = 0; cell < total; cell++) {
			cells.push_back(cell);
		}
	}
	return cells;
}

// One cell of a Sprite Media sheet, in pixels (the whole texture for a static image).
static Size2 _media_cell_size(const Dictionary &p_object, const Size2 &p_texture) {
	if (!StudioScene3D::is_sprite_media(p_object)) {
		return p_texture;
	}
	return Size2(p_texture.x / MAX(int(p_object.get("media_hframes", 1)), 1), p_texture.y / MAX(int(p_object.get("media_vframes", 1)), 1));
}

bool StudioScene3D::is_3d(const Dictionary &p_scene) {
	return String(p_scene.get("world", "")) == "3d";
}

Transform3D StudioScene3D::item_transform(const Dictionary &p_item) {
	return Transform3D(_euler_basis(get_vec3(p_item, "rotation_deg")), get_vec3(p_item, "position"));
}

static bool _is_sprite_kind(const String &p_kind) {
	return p_kind == "sprite_2d" || p_kind == "npc" || p_kind == "player_spawn";
}

Transform3D StudioScene3D::object_transform(const Dictionary &p_object) {
	if (String(p_object.get("kind", "")) == "terrain_3d") { // A heightfield is never rotated or scaled.
		return Transform3D(Basis(), get_vec3(p_object, "position"));
	}
	Transform3D xf = item_transform(p_object);
	if (!is_box_kind(String(p_object.get("kind", "")))) {
		xf.basis = xf.basis * Basis::from_scale(get_vec3(p_object, "scale", Vector3(1, 1, 1)));
	}
	return xf;
}

// ---------------------------------------------------------------------------------------------
// Defaults and normalizing.

Dictionary StudioScene3D::default_object(const String &p_kind) {
	Dictionary object;
	object["id"] = "";
	object["kind"] = p_kind;
	if (p_kind == "prop_3d") {
		object["name"] = "Prop";
		object["prop_id"] = "";
	} else if (p_kind == "trigger_3d") {
		object["name"] = "Trigger";
		object["trigger_type"] = "event";
		object["activation"] = "touch"; // Milestone 3: "touch" or "action" (the interact key).
		object["once"] = true; // Milestone 3: event triggers run once per playtest unless this is off.
		object["event_id"] = "";
		object["target_scene"] = "";
		object["door_id"] = "";
		object["target_door"] = "";
		object["target_position"] = _vec_array(Vector3()); // Exits into a 3D area with no target_door.
		object["attach_to"] = ""; // Milestone 3 QoL: an object ID (or "player") the volume moves with in Play.
		object["display_name"] = ""; // Phase 2: the 3D hover nameplate.
		object["locked"] = false; // Phase 2, exits: shows locked_message instead of leaving.
		object["locked_message"] = "";
		object["transition_video"] = ""; // Phase 2, exits: an .ogv played before the area changes.
	} else if (p_kind == "crowd_zone_3d") {
		object["name"] = "Crowd Zone";
		object["pool"] = ""; // An NPC preset pool.
		object["density"] = 6; // 0-20 walkers.
		object["behavior"] = "pass_through"; // Or "stroll_pause".
	} else if (p_kind == "tile_3d") {
		// A textured quad from a tileset atlas: uv_rect in pixels, size [width, height] in metres.
		object["name"] = "Tile";
		object["tileset_id"] = "";
		object["texture_path"] = "";
		const Dictionary floor = StudioTiles::default_floor_texture();
		object["uv_rect"] = floor["uv_rect"];
		object["size"] = floor["tile_size"];
		object["orientation"] = "floor"; // Or "wall": upright on its bottom centre, facing +Z.
		object["has_collision"] = false;
	} else if (p_kind == "reflection_probe") {
		object["name"] = "Reflection Probe";
		object["intensity"] = 1.0;
		object["max_distance"] = 0.0; // 0: as far as the box.
		object["box_projection"] = true;
		object["interior"] = false;
		object["update_mode"] = "once"; // Or "always", which re-renders six views every frame.
		object["enable_shadows"] = false;
	} else if (p_kind == "decal_3d") {
		object["name"] = "Decal";
		object["albedo_path"] = "";
		object["normal_path"] = "";
		object["orm_path"] = "";
		object["emission_path"] = "";
		object["emission_energy"] = 1.0;
		object["modulate"] = "#ffffffff";
		object["albedo_mix"] = 1.0;
		object["normal_fade"] = 0.0;
		object["upper_fade"] = 0.3;
		object["lower_fade"] = 0.3;
		Dictionary fade;
		fade["enabled"] = false;
		fade["begin"] = 40.0;
		fade["length"] = 10.0;
		object["distance_fade"] = fade;
		object["cull_mask"] = 1048575; // Every render layer.
	} else if (p_kind == "scatter_3d") {
		object["name"] = "Scatter";
		object["region_shape"] = "rect";
		object["source"] = "grass_clump";
		object["prop_id"] = "";
		object["seed"] = 1337;
		object["count"] = 120;
		Array scale_range;
		scale_range.push_back(0.8);
		scale_range.push_back(1.25);
		object["scale_range"] = scale_range;
		Array yaw_range;
		yaw_range.push_back(0);
		yaw_range.push_back(360);
		object["yaw_range_deg"] = yaw_range;
		object["tilt_max_deg"] = 8.0;
		object["min_spacing"] = 0.0;
		object["max_slope_deg"] = 45.0;
		object["align_to_normal"] = false;
		object["ground_snap"] = true;
		object["require_ground"] = false;
		object["cast_shadow"] = false;
		object["visibility_range_end"] = 0.0;
		object["visibility_range_fade_margin"] = 0.0;
		object["color_a"] = "#6ca14c";
		object["color_b"] = "#8fbe58";
		object["material"] = Dictionary();
	} else if (p_kind == "terrain_3d") {
		object["name"] = "Terrain";
		Array cells;
		cells.push_back(32);
		cells.push_back(32);
		object["cells"] = cells;
		Array heights;
		heights.resize(33 * 33);
		heights.fill(0.0);
		object["heights"] = heights;
		Dictionary material;
		material["tint"] = "#6f8a55";
		material["roughness"] = 0.95;
		material["triplanar"] = true;
		object["material"] = material;
		object["uv_scale"] = 1.0;
		object["cast_shadow"] = true;
		object["has_collision"] = true;
	} else {
		object["name"] = p_kind == "npc" ? "NPC" : (p_kind == "player_spawn" ? "Player" : "Sprite");
		if (p_kind == "npc") {
			object["character_id"] = "";
			// Milestone 3 QoL: talking to the NPC (the interact key within interact_radius metres) runs event_id,
			// wherever it has walked. once: only the first time.
			object["event_id"] = "";
			object["interact_radius"] = 1.2;
			object["once"] = false;
			object["display_name"] = ""; // Phase 2: the hover nameplate (else the character's Display Name).
			object["facing"] = "down"; // Phase 2: down / up / left / right (side sheets only use left / right).
			object["passable"] = true; // Phase 2: false blocks the player.
		} else if (p_kind == "player_spawn") {
			object["character_id"] = ""; // Phase 2: the player's character (empty: the first in characters.json).
		}
		object["texture_path"] = "";
		object["billboard_mode"] = "fixed_y";
		object["filter_nearest"] = true;
		// No "pixel_size": the baseline is SPRITE_PIXEL_SIZE (0.01 m per pixel) and Scale sizes the object. A
		// legacy "pixel_size" in an existing scene is still read.
	}
	object["position"] = _vec_array(Vector3());
	object["rotation_deg"] = _vec_array(Vector3());
	if (p_kind != "trigger_3d") {
		// Crowd zones fade their walkers with it. A probe has nothing to fade: its 0 keeps a build from before
		// probes, which draws unknown kinds as sprites, from showing a placeholder there.
		object["opacity"] = (p_kind == "reflection_probe" || p_kind == "decal_3d" || p_kind == "scatter_3d" || p_kind == "terrain_3d") ? 0.0 : 1.0; // As a probe: hidden in older builds.
	}
	if (p_kind == "trigger_3d") {
		object["size"] = _vec_array(Vector3(1, 2, 1));
	} else if (p_kind == "crowd_zone_3d") {
		object["size"] = _vec_array(Vector3(6, 2, 3));
	} else if (p_kind == "reflection_probe") {
		object["size"] = _vec_array(Vector3(8, 4, 8));
	} else if (p_kind == "decal_3d") {
		object["size"] = _vec_array(Vector3(1, 1, 1));
	} else if (p_kind == "scatter_3d") {
		object["size"] = _vec_array(Vector3(6, 2, 6));
	} else if (p_kind == "terrain_3d") {
		Array size; // [X, Z] in metres.
		size.push_back(16);
		size.push_back(16);
		object["size"] = size;
	} else {
		object["scale"] = _vec_array(Vector3(1, 1, 1));
	}
	return object;
}

Dictionary StudioScene3D::default_light(const String &p_type) {
	Dictionary light;
	light["name"] = p_type == "directional" ? "Sun" : (p_type == "spot" ? "Spot Light" : "Light");
	light["type"] = p_type;
	light["position"] = _vec_array(p_type == "directional" ? Vector3(0, 5, 0) : Vector3(0, 3, 0));
	light["rotation_deg"] = _vec_array(p_type == "omni" ? Vector3() : Vector3(-50, -30, 0));
	light["color"] = "#ffffff";
	light["energy"] = 1.0;
	light["range"] = 8.0;
	light["spot_angle"] = 45.0;
	light["shadow_enabled"] = p_type == "directional";
	light["shadow_blur"] = 1.0;
	light["id"] = ""; // Phase 2: set_light targets lights by ID.
	if (p_type != "directional") {
		light["god_ray"] = false; // Volumetric rays (StudioGodRays); they turn shadows on.
		light["ray_opacity"] = 0.25;
	}
	return light;
}

Dictionary StudioScene3D::default_marker(const String &p_id, const Transform3D &p_from, real_t p_fov) {
	Dictionary marker;
	marker["id"] = p_id;
	marker["name"] = p_id;
	set_vec3(marker, "position", p_from.origin);
	const Vector3 euler = p_from.basis.orthonormalized().get_euler();
	set_vec3(marker, "rotation_deg", Vector3(Math::rad_to_deg(euler.x), Math::rad_to_deg(euler.y), Math::rad_to_deg(euler.z)));
	marker["fov"] = p_fov;
	return marker;
}

// Adds every key of p_defaults that p_target doesn't have.
static void _fill_defaults(Dictionary &r_target, const Dictionary &p_defaults) {
	const Array keys = p_defaults.keys();
	for (const Variant &key : keys) {
		if (!r_target.has(key)) {
			r_target[key] = p_defaults[key];
		}
	}
}

static Dictionary _default_camera() {
	Dictionary camera;
	camera["position"] = _vec_array(Vector3(0, 1.6, 9));
	camera["rotation_deg"] = _vec_array(Vector3(-4, 0, 0));
	camera["fov"] = 30.0;
	camera["markers"] = Array();
	return camera;
}

static Dictionary _default_environment() {
	Dictionary fog;
	fog["enabled"] = false;
	fog["mode"] = "exponential";
	fog["color"] = "#8a8f9a";
	fog["density"] = 0.02;
	fog["start"] = 8.0;
	fog["end"] = 40.0;
	// A gradient sky (ProceduralSkyMaterial) in place of the flat background_color, when enabled.
	Dictionary sky;
	sky["enabled"] = false;
	sky["top_color"] = "#3b5b8c";
	sky["horizon_color"] = "#c9d6e8";
	sky["ground_color"] = "#2a2a2a";
	sky["energy"] = 1.0;
	// Glow (bloom) on bright pixels.
	Dictionary glow;
	glow["enabled"] = false;
	glow["intensity"] = 0.8;
	glow["strength"] = 1.0;
	glow["bloom"] = 0.0;
	glow["hdr_threshold"] = 1.0;
	Dictionary environment;
	environment["background_color"] = "#2a2f3d";
	environment["ambient_color"] = "#a0a8c0";
	environment["ambient_energy"] = 0.6;
	environment["fog"] = fog;
	environment["sky"] = sky;
	environment["glow"] = glow;
	// Tonemapping and screen-space lighting. "linear" when a legacy file omits them; new scenes pick "agx".
	environment["tonemap_mode"] = "linear";
	environment["tonemap_exposure"] = 1.0;
	Dictionary ssao;
	ssao["enabled"] = false;
	ssao["radius"] = 1.0;
	ssao["intensity"] = 2.0;
	environment["ssao"] = ssao;
	Dictionary ssil;
	ssil["enabled"] = false;
	ssil["radius"] = 5.0;
	ssil["intensity"] = 1.0;
	environment["ssil"] = ssil;
	environment["sky_radiance"] = false; // Sky lights the ambient instead of ambient_color (needs the sky on).
	return environment;
}

Dictionary StudioScene3D::default_environment() {
	return _default_environment();
}

Dictionary StudioScene3D::optional_environment() {
	Dictionary fog; // Extras of the "fog" block.
	fog["sky_affect"] = 1.0;
	fog["height"] = 0.0;
	fog["height_density"] = 0.0;
	fog["depth_curve"] = 1.0; // Linear fog only.
	fog["sun_scatter"] = 0.0;
	fog["aerial_perspective"] = 0.0;
	Dictionary ssr;
	ssr["enabled"] = false;
	ssr["max_steps"] = 64;
	ssr["fade_in"] = 0.15;
	ssr["fade_out"] = 2.0;
	ssr["depth_tolerance"] = 0.5;
	Dictionary sdfgi;
	sdfgi["enabled"] = false;
	sdfgi["cascades"] = 4;
	sdfgi["min_cell_size"] = 0.2;
	sdfgi["use_occlusion"] = false;
	sdfgi["energy"] = 1.0;
	Dictionary volumetric;
	volumetric["enabled"] = false;
	volumetric["density"] = 0.02;
	volumetric["albedo"] = "#ffffff";
	volumetric["emission"] = "#000000";
	volumetric["emission_energy"] = 1.0;
	volumetric["anisotropy"] = 0.2;
	volumetric["length"] = 64.0;
	volumetric["ambient_inject"] = 0.0;
	volumetric["sky_affect"] = 1.0;
	volumetric["detail_spread"] = 2.0;
	Dictionary adjustments;
	adjustments["enabled"] = false;
	adjustments["brightness"] = 1.0;
	adjustments["contrast"] = 1.0;
	adjustments["saturation"] = 1.0;
	adjustments["color_correction"] = ""; // A res:// Texture3D (LUT) or GradientTexture1D.
	Dictionary environment;
	environment["ambient_source"] = ""; // Unset: the sky_radiance rule.
	environment["reflected_light_source"] = ""; // Unset: the engine's default (the background).
	environment["fog"] = fog;
	environment["ssr"] = ssr;
	environment["sdfgi"] = sdfgi;
	environment["volumetric_fog"] = volumetric;
	environment["adjustments"] = adjustments;
	return environment;
}

Dictionary StudioScene3D::default_dof() {
	// Framed for the 30 degree side scroll camera, about 9 m from the player.
	Dictionary near_side;
	near_side["enabled"] = false;
	near_side["distance"] = 5.0;
	near_side["transition"] = 2.0;
	Dictionary far_side;
	far_side["enabled"] = false;
	far_side["distance"] = 13.0;
	far_side["transition"] = 6.0;
	Dictionary dof;
	dof["near"] = near_side;
	dof["far"] = far_side;
	dof["amount"] = 0.06;
	return dof;
}

Dictionary StudioScene3D::default_scene(const String &p_id, const String &p_title) {
	Dictionary scene;
	scene["schema_version"] = 2;
	scene["world"] = "3d";
	scene["id"] = p_id;
	scene["title"] = p_title;
	scene["chapter"] = 1;
	scene["music"] = "";
	scene["movement"] = "side";
	scene["sprite_sheet"] = "auto";
	scene["walk_speed"] = 4.2;
	scene["floor_height"] = 0.0;
	scene["character_shadows"] = true;
	scene["weather_preset"] = "none";
	scene["weather_intensity"] = 1.0;
	scene["camera_follow_player"] = true;
	scene["use_bounds"] = false;
	scene["bounds_min"] = _vec_array(Vector3(-10, -1, -10));
	scene["bounds_max"] = _vec_array(Vector3(10, 10, 10));
	scene["camera"] = _default_camera();
	Dictionary new_environment = _default_environment();
	new_environment["tonemap_mode"] = "agx"; // New scenes only; omitted keys in old files stay linear.
	scene["environment"] = new_environment;
	Array lights;
	lights.push_back(default_light("directional"));
	scene["lights"] = lights;
	scene["objects"] = Array();
	return scene;
}

Dictionary StudioScene3D::default_map(const String &p_id, const String &p_title) {
	Dictionary map = default_scene(p_id, p_title);
	map["movement"] = "free";
	// Phase 6A: new maps only. Loading never adds these, so existing files walk as before.
	map["ground_snap"] = true;
	map["walk_slide"] = true;
	Dictionary camera = map["camera"];
	camera["position"] = _vec_array(Vector3(0, 12, 10));
	camera["rotation_deg"] = _vec_array(Vector3(-50, 0, 0));
	camera["fov"] = 40.0;
	map["camera"] = camera;
	return map;
}

static const StudioScene3D::NumberRange NUMBER_RANGES[] = {
	{ "walk_speed", 0.1, 50.0 },
	{ "floor_height", -10000.0, 10000.0 },
	{ "weather_intensity", 0.0, 3.0 },
	{ "environment.sky.energy", 0.0, 16.0 },
	{ "environment.glow.intensity", 0.0, 8.0 },
	{ "environment.glow.strength", 0.0, 2.0 },
	{ "environment.glow.bloom", 0.0, 1.0 },
	{ "environment.glow.hdr_threshold", 0.0, 4.0 },
	{ "environment.tonemap_exposure", 0.1, 4.0 },
	{ "environment.ssao.radius", 0.01, 16.0 },
	{ "environment.ssao.intensity", 0.0, 16.0 },
	{ "environment.ssil.radius", 0.01, 16.0 },
	{ "environment.ssil.intensity", 0.0, 16.0 },
	// Optional settings: held only where a file has the key.
	{ "environment.fog.sky_affect", 0.0, 1.0 },
	{ "environment.fog.height", -1024.0, 1024.0 },
	{ "environment.fog.height_density", -16.0, 16.0 },
	{ "environment.fog.depth_curve", 0.05, 16.0 },
	{ "environment.fog.sun_scatter", 0.0, 8.0 },
	{ "environment.fog.aerial_perspective", 0.0, 1.0 },
	{ "environment.ssr.max_steps", 32.0, 512.0 },
	{ "environment.ssr.fade_in", 0.0, 16.0 },
	{ "environment.ssr.fade_out", 0.0, 128.0 },
	{ "environment.ssr.depth_tolerance", 0.01, 128.0 },
	{ "environment.sdfgi.cascades", 1.0, 8.0 },
	{ "environment.sdfgi.min_cell_size", 0.01, 64.0 },
	{ "environment.sdfgi.energy", 0.0, 16.0 },
	{ "environment.volumetric_fog.density", 0.0, 1.0 },
	{ "environment.volumetric_fog.emission_energy", 0.0, 1024.0 },
	{ "environment.volumetric_fog.anisotropy", -0.9, 0.9 },
	{ "environment.volumetric_fog.length", 0.5, 1024.0 },
	{ "environment.volumetric_fog.ambient_inject", 0.0, 16.0 },
	{ "environment.volumetric_fog.sky_affect", 0.0, 1.0 },
	{ "environment.volumetric_fog.detail_spread", 0.5, 6.0 },
	{ "environment.adjustments.brightness", 0.0, 8.0 },
	{ "environment.adjustments.contrast", 0.0, 8.0 },
	{ "environment.adjustments.saturation", 0.0, 8.0 },
	{ "environment.wind.strength", 0.0, 2.0 },
	{ "environment.wind.direction_deg", -360.0, 360.0 },
	{ "environment.wind.speed", 0.0, 8.0 },
	{ "environment.wind.gust", 0.0, 1.0 },
	{ "camera.dof.amount", 0.0, 1.0 },
	{ "camera.dof.near.distance", 0.01, 8192.0 },
	{ "camera.dof.near.transition", 0.0, 8192.0 },
	{ "camera.dof.far.distance", 0.01, 8192.0 },
	{ "camera.dof.far.transition", 0.0, 8192.0 },
};

const StudioScene3D::NumberRange *StudioScene3D::get_number_ranges(int &r_count) {
	r_count = int(std::size(NUMBER_RANGES));
	return NUMBER_RANGES;
}

static double _in_range(const char *p_path, double p_value) {
	for (const StudioScene3D::NumberRange &range : NUMBER_RANGES) {
		if (strcmp(range.path, p_path) == 0) {
			return CLAMP(p_value, range.min, range.max);
		}
	}
	return p_value;
}

static bool _is_numeric(const Variant &p_value) {
	return p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT;
}

// p_dict[p_key] held to its limits; p_fallback when it isn't a number.
static double _setting(const Dictionary &p_dict, const char *p_key, double p_fallback, double p_min, double p_max) {
	const Variant value = p_dict.get(p_key, Variant());
	return CLAMP(_is_numeric(value) ? double(value) : p_fallback, p_min, p_max);
}

// A decal projects along its local -Y onto what's inside its box. A missing albedo file shows magenta; other
// missing maps are left out. Keep in step with scene3d_builder.gd.
static Decal *_make_decal(const Dictionary &p_object, const Vector3 &p_size) {
	Decal *decal = memnew(Decal);
	decal->set_name("Decal");
	decal->set_size(p_size);
	static const char *PATH_KEYS[] = { "albedo_path", "normal_path", "orm_path", "emission_path" };
	for (int slot = 0; slot < Decal::TEXTURE_MAX; slot++) {
		const String path = String(p_object.get(PATH_KEYS[slot], ""));
		if (path.is_empty()) {
			continue;
		}
		Ref<Texture2D> texture;
		if (ResourceLoader::exists(path)) {
			texture = ResourceLoader::load(path);
		}
		if (texture.is_null() && slot == Decal::TEXTURE_ALBEDO) {
			Ref<Image> image = Image::create_empty(4, 4, false, Image::FORMAT_RGBA8);
			image->fill(Color(1, 0, 1));
			texture = ImageTexture::create_from_image(image);
		}
		if (texture.is_valid()) {
			decal->set_texture(Decal::DecalTexture(slot), texture);
		}
	}
	decal->set_emission_energy(_setting(p_object, "emission_energy", 1.0, 0.0, 16.0));
	decal->set_modulate(Color::from_string(String(p_object.get("modulate", "#ffffffff")), Color(1, 1, 1)));
	decal->set_albedo_mix(_setting(p_object, "albedo_mix", 1.0, 0.0, 1.0));
	decal->set_normal_fade(_setting(p_object, "normal_fade", 0.0, 0.0, 0.999));
	decal->set_upper_fade(_setting(p_object, "upper_fade", 0.3, 0.0, 8.0));
	decal->set_lower_fade(_setting(p_object, "lower_fade", 0.3, 0.0, 8.0));
	const Variant stored_fade = p_object.get("distance_fade", Variant());
	const Dictionary fade = stored_fade.get_type() == Variant::DICTIONARY ? Dictionary(stored_fade) : Dictionary();
	decal->set_enable_distance_fade(fade.get("enabled", false).booleanize());
	decal->set_distance_fade_begin(_setting(fade, "begin", 40.0, 0.0, 4096.0));
	decal->set_distance_fade_length(_setting(fade, "length", 10.0, 0.0, 4096.0));
	uint32_t mask = uint32_t(_setting(p_object, "cull_mask", 1048575.0, 0.0, 1048575.0));
	if (!p_object.get("affect_sprites", false).booleanize()) {
		mask &= ~StudioScene3D::SPRITE_LAYER; // The saved mask is left as it is.
	}
	decal->set_cull_mask(mask);
	return decal;
}

static Dictionary _block(const Dictionary &p_dict, const char *p_key) {
	const Variant value = p_dict.get(p_key, Variant());
	return value.get_type() == Variant::DICTIONARY ? Dictionary(value) : Dictionary();
}

// Holds an optional key to its limits where the file has it; nothing is added, so older files don't change.
static void _clamp_present(Dictionary &r_scene, const StudioScene3D::NumberRange &p_range) {
	const Vector<String> path = String(p_range.path).split(".");
	Dictionary block = r_scene;
	for (int i = 0; i < path.size() - 1; i++) {
		const Variant next = block.get(path[i], Variant());
		if (next.get_type() != Variant::DICTIONARY) {
			return;
		}
		block = next;
	}
	const String key = path[path.size() - 1];
	const Variant value = block.get(key, Variant());
	if (_is_numeric(value) && (double(value) < p_range.min || double(value) > p_range.max)) {
		block[key] = CLAMP(double(value), p_range.min, p_range.max);
	}
}

Dictionary StudioScene3D::normalize(const Dictionary &p_scene) {
	Dictionary scene = p_scene;
	scene["world"] = "3d";
	if (!scene.has("schema_version") || int(scene["schema_version"]) < 2) {
		scene["schema_version"] = 2;
	}
	if (!scene.has("id")) {
		scene["id"] = "";
	}
	if (!scene.has("title")) {
		scene["title"] = "";
	}
	if (!scene.has("chapter")) {
		scene["chapter"] = 1;
	}
	if (!scene.has("music")) {
		scene["music"] = "";
	}
	// Milestone 3: "side" moves the player along X only, "free" on X and Z (3D maps default to free).
	const String movement = String(scene.get("movement", "side"));
	scene["movement"] = movement == "free" ? "free" : "side";
	// Milestone 3 QoL: which character sheet the player and NPCs use, and the player's walking speed (m/s).
	const String sprite_sheet = String(scene.get("sprite_sheet", "auto"));
	scene["sprite_sheet"] = (sprite_sheet == "side" || sprite_sheet == "rpg") ? sprite_sheet : String("auto");
	const Variant walk_speed = scene.get("walk_speed", Variant());
	scene["walk_speed"] = (walk_speed.get_type() == Variant::INT || walk_speed.get_type() == Variant::FLOAT) ? _in_range("walk_speed", double(walk_speed)) : 4.2;
	// The baseline floor, and the weather the area starts with.
	const Variant floor_height = scene.get("floor_height", Variant());
	scene["floor_height"] = (floor_height.get_type() == Variant::INT || floor_height.get_type() == Variant::FLOAT) ? _in_range("floor_height", double(floor_height)) : 0.0;
	scene["character_shadows"] = has_character_shadows(scene);
	const String weather_preset = String(scene.get("weather_preset", "none"));
	scene["weather_preset"] = StudioWeather3D::is_preset(weather_preset) ? weather_preset : String("none");
	const Variant weather_intensity = scene.get("weather_intensity", Variant());
	scene["weather_intensity"] = (weather_intensity.get_type() == Variant::INT || weather_intensity.get_type() == Variant::FLOAT) ? _in_range("weather_intensity", double(weather_intensity)) : 1.0;
	// Milestone 3 Part 2: the Play camera keeps its offset from the player; walk bounds are used only when
	// use_bounds is on (else Play limits walking to the objects' box plus 1 m).
	if (!scene.has("camera_follow_player")) {
		scene["camera_follow_player"] = true;
	}
	if (!scene.has("use_bounds")) {
		scene["use_bounds"] = false;
	}
	if (!scene.has("bounds_min")) {
		scene["bounds_min"] = _vec_array(Vector3(-10, -1, -10));
	}
	if (!scene.has("bounds_max")) {
		scene["bounds_max"] = _vec_array(Vector3(10, 10, 10));
	}
	Dictionary camera = scene.get("camera", Dictionary());
	_fill_defaults(camera, _default_camera());
	scene["camera"] = camera;
	Dictionary environment = scene.get("environment", Dictionary());
	_fill_defaults(environment, _default_environment());
	// Each nested block gets its missing keys (older files have no sky or glow: both default to off).
	const Dictionary environment_defaults = _default_environment();
	static const char *ENVIRONMENT_BLOCKS[] = { "fog", "sky", "glow", "ssao", "ssil" };
	for (const char *block_key : ENVIRONMENT_BLOCKS) {
		const Variant existing = environment.get(block_key, Variant());
		Dictionary block = existing.get_type() == Variant::DICTIONARY ? Dictionary(existing) : Dictionary();
		_fill_defaults(block, Dictionary(environment_defaults[block_key]));
		environment[block_key] = block;
	}
	Dictionary sky = environment["sky"];
	sky["energy"] = _in_range("environment.sky.energy", double(sky.get("energy", 1.0)));
	Dictionary glow = environment["glow"];
	glow["intensity"] = _in_range("environment.glow.intensity", double(glow.get("intensity", 0.8)));
	glow["strength"] = _in_range("environment.glow.strength", double(glow.get("strength", 1.0)));
	glow["bloom"] = _in_range("environment.glow.bloom", double(glow.get("bloom", 0.0)));
	glow["hdr_threshold"] = _in_range("environment.glow.hdr_threshold", double(glow.get("hdr_threshold", 1.0)));
	const String tonemap_mode = String(environment.get("tonemap_mode", "linear"));
	environment["tonemap_mode"] = (tonemap_mode == "filmic" || tonemap_mode == "aces" || tonemap_mode == "agx") ? tonemap_mode : String("linear");
	environment["tonemap_exposure"] = _in_range("environment.tonemap_exposure", double(environment.get("tonemap_exposure", 1.0)));
	Dictionary ssao = environment["ssao"];
	ssao["radius"] = _in_range("environment.ssao.radius", double(ssao.get("radius", 1.0)));
	ssao["intensity"] = _in_range("environment.ssao.intensity", double(ssao.get("intensity", 2.0)));
	Dictionary ssil = environment["ssil"];
	ssil["radius"] = _in_range("environment.ssil.radius", double(ssil.get("radius", 5.0)));
	ssil["intensity"] = _in_range("environment.ssil.intensity", double(ssil.get("intensity", 1.0)));
	environment["sky_radiance"] = environment.get("sky_radiance", false).booleanize();
	scene["environment"] = environment;
	for (const NumberRange &range : NUMBER_RANGES) {
		const String path = range.path;
		for (const char *prefix : { "environment.fog.", "environment.ssr.", "environment.sdfgi.", "environment.volumetric_fog.", "environment.adjustments.", "camera.dof." }) {
			if (path.begins_with(prefix)) {
				_clamp_present(scene, range);
			}
		}
	}

	Array lights = scene.get("lights", Array());
	for (int i = 0; i < lights.size(); i++) {
		Dictionary light = lights[i];
		String type = String(light.get("type", "omni"));
		if (type != "directional" && type != "omni" && type != "spot") {
			type = "omni";
		}
		light["type"] = type;
		_fill_defaults(light, default_light(type));
		for (const char *bias : { "shadow_bias", "shadow_normal_bias" }) {
			const Variant value = light.get(bias, Variant());
			if (_is_numeric(value) && (double(value) < 0.0 || double(value) > 10.0)) {
				light[bias] = CLAMP(double(value), 0.0, 10.0);
			}
		}
		lights[i] = light;
	}
	scene["lights"] = lights;

	Array objects = scene.get("objects", Array());
	PackedStringArray used;
	for (int i = 0; i < objects.size(); i++) {
		const Dictionary object = objects[i];
		used.push_back(String(object.get("id", "")));
	}
	for (int i = 0; i < objects.size(); i++) {
		Dictionary object = objects[i];
		const String kind = String(object.get("kind", "prop_3d"));
		object["kind"] = kind;
		_fill_defaults(object, default_object(kind));
		if (String(object["id"]).is_empty()) {
			int n = 1;
			while (used.has(vformat("obj_%d", n))) {
				n++;
			}
			object["id"] = vformat("obj_%d", n);
			used.push_back(String(object["id"]));
		}
		objects[i] = object;
	}
	scene["objects"] = objects;

	// Hierarchy folders and the floor texture are optional: older files stay as they are.
	PackedStringArray folder_ids;
	if (scene.get("folders", Variant()).get_type() == Variant::ARRAY) {
		const Array source = scene["folders"];
		Array folders;
		PackedStringArray taken;
		for (int i = 0; i < source.size(); i++) {
			if (source[i].get_type() == Variant::DICTIONARY) {
				taken.push_back(String(Dictionary(source[i]).get("id", "")));
			}
		}
		for (int i = 0; i < source.size(); i++) {
			if (source[i].get_type() != Variant::DICTIONARY) {
				continue;
			}
			Dictionary folder = source[i];
			String id = String(folder.get("id", ""));
			if (id.is_empty() || folder_ids.has(id)) {
				int n = 1;
				while (taken.has(vformat("folder_%d", n))) {
					n++;
				}
				id = vformat("folder_%d", n);
				taken.push_back(id);
				folder["id"] = id;
			}
			if (!folder.has("name")) {
				folder["name"] = "Folder";
			}
			folder["collapsed"] = folder.get("collapsed", false).booleanize();
			folder["editor_locked"] = folder.get("editor_locked", false).booleanize();
			folder_ids.push_back(id);
			folders.push_back(folder);
		}
		scene["folders"] = folders;
	}
	const Array foldered[] = { lights, objects };
	for (const Array &list : foldered) {
		for (int i = 0; i < list.size(); i++) {
			Dictionary item = list[i];
			if (item.has("folder_id") && !folder_ids.has(String(item["folder_id"]))) {
				item.erase("folder_id");
			}
		}
	}
	if (scene.get("floor_texture", Variant()).get_type() == Variant::DICTIONARY) {
		Dictionary floor = scene["floor_texture"];
		_fill_defaults(floor, StudioTiles::default_floor_texture());
	}
	return scene;
}

Dictionary StudioScene3D::find_folder(const Dictionary &p_scene, const String &p_folder_id) {
	const Variant list = p_scene.get("folders", Variant());
	if (p_folder_id.is_empty() || list.get_type() != Variant::ARRAY) {
		return Dictionary();
	}
	const Array folders = list;
	for (int i = 0; i < folders.size(); i++) {
		if (folders[i].get_type() == Variant::DICTIONARY && String(Dictionary(folders[i]).get("id", "")) == p_folder_id) {
			return folders[i];
		}
	}
	return Dictionary();
}

bool StudioScene3D::is_item_locked(const Dictionary &p_scene, const Dictionary &p_item) {
	if (p_item.get("editor_locked", false).booleanize()) {
		return true;
	}
	return find_folder(p_scene, String(p_item.get("folder_id", ""))).get("editor_locked", false).booleanize();
}

Dictionary StudioScene3D::convert_from_2d(const Dictionary &p_scene_2d, const String &p_new_id) {
	Dictionary scene = default_scene(p_new_id, String(p_scene_2d.get("title", p_new_id)));
	scene["chapter"] = int(p_scene_2d.get("chapter", 1));
	scene["music"] = String(p_scene_2d.get("music", ""));
	const double width = double(p_scene_2d.get("width", 1920));
	const double floor_y = double(p_scene_2d.get("floor_y", 860));
	auto to_world = [&](double p_x, double p_y) {
		return Vector3((p_x - width * 0.5) / 100.0, (floor_y - p_y) / 100.0, 0.0);
	};

	Array objects;
	int counter = 1;
	auto add = [&](Dictionary p_object) {
		p_object["id"] = vformat("obj_%d", counter++);
		objects.push_back(p_object);
	};
	const Array props = p_scene_2d.get("props", Array());
	for (int i = 0; i < props.size(); i++) {
		const Dictionary prop = props[i];
		Dictionary object = default_object("sprite_2d");
		object["name"] = String(prop.get("id", "Prop"));
		object["texture_path"] = String(prop.get("texture", ""));
		set_vec3(object, "position", to_world(double(prop.get("x", 0)), double(prop.get("y", 0))));
		const double scale = double(prop.get("scale", 1.0));
		set_vec3(object, "scale", Vector3(scale, scale, scale));
		add(object);
	}
	const Array cast = p_scene_2d.get("characters", Array());
	for (int i = 0; i < cast.size(); i++) {
		const Dictionary member = cast[i];
		Dictionary object = default_object("npc");
		object["name"] = String(member.get("character_id", "NPC"));
		object["character_id"] = String(member.get("character_id", ""));
		set_vec3(object, "position", to_world(double(member.get("x", 0)), double(member.get("y", 0))));
		const double scale = double(member.get("scale", 1.0));
		set_vec3(object, "scale", Vector3(scale, scale, scale));
		add(object);
	}
	const Dictionary start = p_scene_2d.get("start", Dictionary());
	if (!start.is_empty()) {
		Dictionary object = default_object("player_spawn");
		set_vec3(object, "position", to_world(double(start.get("x", 0)), double(start.get("y", 0))));
		add(object);
	}
	for (int pass = 0; pass < 2; pass++) {
		const Array volumes = p_scene_2d.get(pass == 0 ? "exits" : "triggers", Array());
		for (int i = 0; i < volumes.size(); i++) {
			const Dictionary volume = volumes[i];
			Dictionary object = default_object("trigger_3d");
			object["name"] = String(volume.get("id", "Trigger"));
			object["trigger_type"] = pass == 0 ? "exit" : "event";
			object["event_id"] = String(volume.get("event_id", ""));
			if (pass == 0) {
				object["door_id"] = String(volume.get("id", ""));
				object["target_door"] = String(volume.get("target_door", ""));
			}
			const double w = double(volume.get("width", 100)) / 100.0;
			const double h = double(volume.get("height", 200)) / 100.0;
			Vector3 position = to_world(double(volume.get("x", 0)), double(volume.get("y", 0)));
			position.y += h * 0.5;
			set_vec3(object, "position", position);
			set_vec3(object, "size", Vector3(w, h, 1.0));
			add(object);
		}
	}
	scene["objects"] = objects;
	if (!start.is_empty()) {
		Dictionary start_copy;
		const Vector3 spawn = to_world(double(start.get("x", 0)), 0);
		start_copy["x"] = spawn.x;
		start_copy["z"] = 0.0;
		scene["start"] = start_copy;
	}
	return normalize(scene);
}

// ---------------------------------------------------------------------------------------------
// Sprites, bounds.

static Ref<Texture2D> _object_texture(const Dictionary &p_object, bool &r_placeholder) {
	r_placeholder = false;
	const String path = String(p_object.get("texture_path", ""));
	if (!path.is_empty() && ResourceLoader::exists(path)) {
		Ref<Texture2D> texture = ResourceLoader::load(path);
		if (texture.is_valid()) {
			return texture;
		}
	}
	r_placeholder = true;
	const String kind = String(p_object.get("kind", ""));
	const Color color = kind == "npc" ? Color(0.35, 0.55, 0.95) : (kind == "player_spawn" ? Color(0.4, 0.85, 0.45) : Color(0.7, 0.7, 0.7));
	Ref<Image> image = Image::create_empty(PLACEHOLDER_WIDTH, PLACEHOLDER_HEIGHT, false, Image::FORMAT_RGBA8);
	image->fill(color);
	return ImageTexture::create_from_image(image);
}

// ---------------------------------------------------------------------------------------------
// Character sheets (Milestone 3 QoL).

static constexpr const char *SHEET_FACING_ROWS[] = { "down", "left", "right", "up" }; // RPG Maker MZ row order.
static constexpr const char *CHARACTERS_JSON = "res://data/characters.json";

static int _sheet_int(const Dictionary &p_dict, const String &p_key, int p_default) {
	const Variant value = p_dict.get(p_key, Variant());
	return (value.get_type() == Variant::INT || value.get_type() == Variant::FLOAT) ? int(value) : p_default;
}

static String _sheet_string(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, Variant());
	return value.get_type() == Variant::STRING ? String(value) : String();
}

static Array _sheet_array(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, Variant());
	return value.get_type() == Variant::ARRAY ? Array(value) : Array();
}

Vector<int> StudioScene3D::animation_cells(const Dictionary &p_animation, int p_columns) {
	Vector<int> cells;
	const Array frames = _sheet_array(p_animation, "frames");
	if (!frames.is_empty()) {
		for (int i = 0; i < frames.size(); i++) {
			cells.push_back(frames[i]);
		}
		return cells;
	}
	const int first = _sheet_int(p_animation, "row", 0) * p_columns + _sheet_int(p_animation, "start_frame", 0);
	for (int i = 0; i < MAX(1, _sheet_int(p_animation, "frame_count", 1)); i++) {
		cells.push_back(first + i);
	}
	return cells;
}

// The animation of p_list called p_name (empty when there is none).
static Dictionary _sheet_animation(const Array &p_list, const String &p_name) {
	for (int i = 0; i < p_list.size(); i++) {
		if (p_list[i].get_type() == Variant::DICTIONARY && _sheet_string(p_list[i], "name") == p_name) {
			return p_list[i];
		}
	}
	return Dictionary();
}

bool StudioScene3D::character_frame(const Dictionary &p_record, const Ref<Texture2D> &p_sheet, bool p_rpg, const String &p_facing, bool p_moving, const String &p_animation, real_t p_time, Rect2 &r_region, bool &r_mirror, const String &p_side_facing, bool p_rested) {
	r_mirror = false;
	if (p_sheet.is_null()) {
		return false;
	}
	if (p_rpg) {
		const int columns = CLAMP(_sheet_int(p_record, "rpg_columns", 3), 1, 64);
		const int rows = CLAMP(_sheet_int(p_record, "rpg_rows", 4), 1, 64);
		const Size2 frame(p_sheet->get_width() / columns, p_sheet->get_height() / rows);
		int row = 0;
		for (int r = 0; r < int(std_size(SHEET_FACING_ROWS)); r++) {
			if (p_facing == SHEET_FACING_ROWS[r]) {
				row = MIN(r, rows - 1);
			}
		}
		// The character's own RPG animations first: walk_<facing> while moving, idle_<facing> (or idle) while
		// standing. Without them, the standard rows play a 0-1-2-1 walk and stand on the middle frame.
		const Array rpg_animations = _sheet_array(p_record, "rpg_animations");
		const String wanted[] = { (p_moving ? String("walk_") : String("idle_")) + p_facing, p_moving ? String() : String("idle") };
		Dictionary animation;
		for (const String &animation_name : wanted) {
			for (int i = 0; i < rpg_animations.size() && animation.is_empty() && !animation_name.is_empty(); i++) {
				if (rpg_animations[i].get_type() == Variant::DICTIONARY && _sheet_string(rpg_animations[i], "name") == animation_name) {
					animation = rpg_animations[i];
				}
			}
		}
		int cell = -1;
		if (!animation.is_empty()) {
			const Vector<int> cells = animation_cells(animation, columns);
			const int fps = MAX(1, _sheet_int(animation, "fps", _sheet_int(p_record, "rpg_fps", 6)));
			cell = cells.is_empty() ? -1 : cells[int(p_time * fps) % cells.size()];
		}
		if (cell < 0 || cell >= columns * rows) {
			static constexpr int WALK_CYCLE[] = { 0, 1, 2, 1 };
			const int column = p_moving ? MIN(WALK_CYCLE[int(p_time * 6.0) % 4], columns - 1) : (columns >= 3 ? 1 : 0);
			cell = row * columns + column;
		}
		r_region = Rect2(Vector2(cell % columns, cell / columns) * frame, frame);
		return true;
	}
	const int columns = MAX(1, _sheet_int(p_record, "columns", 13));
	const int rows = MAX(1, _sheet_int(p_record, "rows", 4));
	const Size2 frame(p_sheet->get_width() / columns, p_sheet->get_height() / rows);
	const Array animations = _sheet_array(p_record, "animations");
	String facing = p_facing;
	Dictionary animation;
	if (p_animation.is_empty() && (p_facing == "up" || p_facing == "down")) {
		// Walking away from or toward the camera has rows of its own, when the sheet defines them.
		animation = _sheet_animation(animations, (p_moving ? String("walk_") : String("idle_")) + p_facing);
		if (animation.is_empty()) {
			facing = p_side_facing;
		}
	}
	r_mirror = facing == "left"; // Sprites face right; facing left mirrors the frame.
	if (p_rested && !p_moving && p_animation.is_empty() && animation.is_empty()) {
		r_mirror = false; // The main idle after a walk (not idle_up / idle_down).
	}
	if (animation.is_empty()) {
		animation = _sheet_animation(animations, !p_animation.is_empty() ? p_animation : String(p_moving ? "walk" : "idle"));
	}
	if (animation.is_empty() && !animations.is_empty() && animations[0].get_type() == Variant::DICTIONARY) {
		animation = animations[0];
	}
	const Vector<int> cells = animation_cells(animation, columns);
	const int fps = MAX(1, _sheet_int(animation, "fps", _sheet_int(p_record, "fps", 8)));
	const int index = cells.is_empty() ? 0 : cells[int(p_time * fps) % cells.size()];
	r_region = Rect2(Vector2(index % columns, index / columns) * frame, frame);
	return true;
}

bool StudioScene3D::uses_rpg_sheet(const Dictionary &p_scene) {
	const String sheet = String(p_scene.get("sprite_sheet", "auto"));
	if (sheet == "rpg") {
		return true;
	}
	if (sheet == "side") {
		return false;
	}
	return String(p_scene.get("movement", "side")) == "free";
}

Dictionary StudioScene3D::load_characters() {
	static Dictionary cache;
	static uint64_t cache_time = 0;
	static bool cached = false;
	if (!FileAccess::exists(CHARACTERS_JSON)) {
		return Dictionary();
	}
	const uint64_t modified = FileAccess::get_modified_time(CHARACTERS_JSON);
	if (cached && modified == cache_time) {
		return cache;
	}
	cache = Dictionary();
	const Variant parsed = JSON::parse_string(FileAccess::get_file_as_string(CHARACTERS_JSON));
	if (parsed.get_type() == Variant::DICTIONARY) {
		const Array list = _sheet_array(parsed, "characters");
		for (int i = 0; i < list.size(); i++) {
			if (list[i].get_type() == Variant::DICTIONARY) {
				const Dictionary record = list[i];
				const String id = _sheet_string(record, "id");
				if (!id.is_empty()) {
					cache[id] = record;
				}
			}
		}
	}
	cache_time = modified;
	cached = true;
	return cache;
}

static Ref<Texture2D> _sheet_texture(const String &p_path) {
	if (p_path.is_empty() || !ResourceLoader::exists(p_path, "Texture2D")) {
		return Ref<Texture2D>();
	}
	return ResourceLoader::load(p_path, "Texture2D");
}

Ref<Texture2D> StudioScene3D::character_sheet(const Dictionary &p_record, bool p_rpg, bool &r_rpg) {
	if (p_rpg) {
		const Ref<Texture2D> rpg = _sheet_texture(_sheet_string(p_record, "rpg_sprite_sheet"));
		if (rpg.is_valid()) {
			r_rpg = true;
			return rpg;
		}
	}
	r_rpg = false;
	return _sheet_texture(_sheet_string(p_record, "sprite_sheet"));
}

// An NPC or Player Spawn without a texture_path shows its character's idle frame (the sheet p_scene's
// sprite_sheet picks), an NPC turned to its facing.
static bool _npc_frame(const Dictionary &p_object, const Dictionary &p_scene, Ref<Texture2D> &r_sheet, Rect2 &r_region, bool &r_mirror) {
	const String kind = String(p_object.get("kind", ""));
	if ((kind != "npc" && kind != "player_spawn") || !String(p_object.get("texture_path", "")).is_empty()) {
		return false;
	}
	const String character_id = String(p_object.get("character_id", ""));
	const Dictionary characters = StudioScene3D::load_characters();
	if (character_id.is_empty() || !characters.has(character_id)) {
		return false;
	}
	const Dictionary record = characters[character_id];
	bool rpg = false;
	r_sheet = StudioScene3D::character_sheet(record, StudioScene3D::uses_rpg_sheet(p_scene), rpg);
	return StudioScene3D::character_frame(record, r_sheet, rpg, StudioScene3D::sheet_facing(p_object, rpg), false, String(), 0, r_region, r_mirror);
}

String StudioScene3D::sheet_facing(const Dictionary &p_object, bool p_rpg) {
	const String facing = String(p_object.get("facing", ""));
	if (p_rpg) {
		return (facing == "up" || facing == "left" || facing == "right") ? facing : String("down");
	}
	return facing == "left" ? String("left") : String("right");
}

AABB StudioScene3D::object_local_bounds(const Dictionary &p_object, const Dictionary &p_scene) {
	const String kind = String(p_object.get("kind", ""));
	if (is_box_kind(kind)) {
		const Vector3 size = get_vec3(p_object, "size", Vector3(1, 2, 1)).maxf(0.05);
		return AABB(-size * 0.5, size);
	}
	if (kind == "tile_3d") {
		return StudioTiles::local_bounds(p_object);
	}
	if (kind == "terrain_3d") {
		const StudioTerrain::Grid grid = StudioTerrain::read_grid(p_object);
		return AABB(Vector3(-grid.width * 0.5, grid.low, -grid.depth * 0.5), Vector3(grid.width, MAX(grid.high - grid.low, 0.05), grid.depth));
	}
	if (_is_sprite_kind(kind)) {
		const double pixel = sprite_pixel_size(p_object);
		const real_t sink = real_t(sprite_settings(p_object, character_record(p_object))["ground_offset_px"]) * pixel;
		Ref<Texture2D> sheet;
		Rect2 region;
		bool mirror = false;
		if (_npc_frame(p_object, p_scene, sheet, region, mirror)) {
			return AABB(Vector3(-region.size.x * pixel * 0.5, -sink, -0.02), Vector3(region.size.x * pixel, region.size.y * pixel, 0.04));
		}
		bool placeholder = false;
		const Ref<Texture2D> texture = _object_texture(p_object, placeholder);
		const Vector2 size = texture.is_valid() ? Vector2(_media_cell_size(p_object, Size2(texture->get_width(), texture->get_height()))) * pixel : Vector2(1, 1.8);
		return AABB(Vector3(-size.x * 0.5, -sink, -0.02), Vector3(size.x, size.y, 0.04)); // Anchored at the feet.
	}
	AABB bounds;
	if (has_inline_prop(p_object)) {
		const Dictionary prop = StudioPropBuilder::normalize(p_object["prop"]);
		bounds = StudioPropBuilder::prop_bounds(prop);
		bounds.position -= StudioPropBuilder::pivot_point(prop);
	} else {
		bounds = StudioPropBuilder::bounds_by_id(String(p_object.get("prop_id", "")));
	}
	if (bounds.size == Vector3()) {
		return AABB(Vector3(-0.25, 0, -0.25), Vector3(0.5, 0.5, 0.5));
	}
	return bounds;
}

// ---------------------------------------------------------------------------------------------
// Walkable surfaces. runtime/core/scene3d_builder.gd is the same math.

static constexpr int WALK_CYLINDER_SIDES = 12;

// A world-space convex solid from faces given in p_xf's space.
static void _add_walk_solid(const Vector<Vector<Vector3>> &p_faces, const Transform3D &p_xf, bool p_standable, Vector<StudioScene3D::WalkSolid> &r_solids, bool p_occludes = true) {
	StudioScene3D::WalkSolid solid;
	solid.standable = p_standable;
	solid.occludes = p_occludes;
	Vector3 centre;
	int count = 0;
	for (const Vector<Vector3> &face : p_faces) {
		StudioScene3D::WalkFace out;
		for (const Vector3 &point : face) {
			const Vector3 world = p_xf.xform(point);
			if (count == 0) {
				solid.bounds = AABB(world, Vector3());
			} else {
				solid.bounds.expand_to(world);
			}
			out.points.push_back(world);
			centre += world;
			count++;
		}
		solid.faces.push_back(out);
	}
	if (count == 0) {
		return;
	}
	centre /= real_t(count);
	for (int f = solid.faces.size() - 1; f >= 0; f--) {
		StudioScene3D::WalkFace &face = solid.faces.write[f];
		// Newell's method, then turned to face away from the solid (mirrored scales flip the winding).
		Vector3 normal;
		Vector3 middle;
		for (int i = 0; i < face.points.size(); i++) {
			const Vector3 a = face.points[i];
			const Vector3 b = face.points[(i + 1) % face.points.size()];
			normal.x += (a.y - b.y) * (a.z + b.z);
			normal.y += (a.z - b.z) * (a.x + b.x);
			normal.z += (a.x - b.x) * (a.y + b.y);
			middle += a;
		}
		middle /= real_t(face.points.size());
		if (normal.length() < 0.000001) {
			solid.faces.remove_at(f); // Flattened to nothing.
			continue;
		}
		normal.normalize();
		face.normal = normal.dot(middle - centre) < 0 ? -normal : normal;
	}
	r_solids.push_back(solid);
}

static Vector<Vector<Vector3>> _box_faces(const AABB &p_box) {
	const Vector3 a = p_box.position;
	const Vector3 b = p_box.get_end();
	Vector<Vector<Vector3>> faces;
	faces.push_back({ Vector3(a.x, b.y, a.z), Vector3(b.x, b.y, a.z), Vector3(b.x, b.y, b.z), Vector3(a.x, b.y, b.z) });
	faces.push_back({ Vector3(a.x, a.y, a.z), Vector3(b.x, a.y, a.z), Vector3(b.x, a.y, b.z), Vector3(a.x, a.y, b.z) });
	faces.push_back({ Vector3(a.x, a.y, a.z), Vector3(b.x, a.y, a.z), Vector3(b.x, b.y, a.z), Vector3(a.x, b.y, a.z) });
	faces.push_back({ Vector3(a.x, a.y, b.z), Vector3(b.x, a.y, b.z), Vector3(b.x, b.y, b.z), Vector3(a.x, b.y, b.z) });
	faces.push_back({ Vector3(a.x, a.y, a.z), Vector3(a.x, a.y, b.z), Vector3(a.x, b.y, b.z), Vector3(a.x, b.y, a.z) });
	faces.push_back({ Vector3(b.x, a.y, a.z), Vector3(b.x, a.y, b.z), Vector3(b.x, b.y, b.z), Vector3(b.x, b.y, a.z) });
	return faces;
}

// A wedge rising toward +Z (like StudioPropBuilder's mesh).
static Vector<Vector<Vector3>> _wedge_faces(const Vector3 &p_half) {
	const Vector3 h = p_half;
	Vector<Vector<Vector3>> faces;
	faces.push_back({ Vector3(-h.x, -h.y, -h.z), Vector3(h.x, -h.y, -h.z), Vector3(h.x, h.y, h.z), Vector3(-h.x, h.y, h.z) });
	faces.push_back({ Vector3(-h.x, -h.y, -h.z), Vector3(h.x, -h.y, -h.z), Vector3(h.x, -h.y, h.z), Vector3(-h.x, -h.y, h.z) });
	faces.push_back({ Vector3(-h.x, -h.y, h.z), Vector3(h.x, -h.y, h.z), Vector3(h.x, h.y, h.z), Vector3(-h.x, h.y, h.z) });
	faces.push_back({ Vector3(-h.x, -h.y, -h.z), Vector3(-h.x, -h.y, h.z), Vector3(-h.x, h.y, h.z) });
	faces.push_back({ Vector3(h.x, -h.y, -h.z), Vector3(h.x, -h.y, h.z), Vector3(h.x, h.y, h.z) });
	return faces;
}

static Vector<Vector<Vector3>> _cylinder_faces(const Vector3 &p_half) {
	Vector<Vector<Vector3>> faces;
	Vector<Vector3> top;
	Vector<Vector3> bottom;
	for (int i = 0; i < WALK_CYLINDER_SIDES; i++) {
		const real_t a = Math::TAU * i / WALK_CYLINDER_SIDES;
		const real_t b = Math::TAU * (i + 1) / WALK_CYLINDER_SIDES;
		const Vector3 from(Math::cos(a) * p_half.x, 0, Math::sin(a) * p_half.x);
		const Vector3 to(Math::cos(b) * p_half.x, 0, Math::sin(b) * p_half.x);
		const Vector3 up(0, p_half.y, 0);
		top.push_back(from + up);
		bottom.push_back(from - up);
		faces.push_back({ from - up, to - up, to + up, from + up });
	}
	faces.push_back(top);
	faces.push_back(bottom);
	return faces;
}

static void _append_prop_solids(const Dictionary &p_object, const Dictionary &p_prop, const Transform3D &p_xf, Vector<StudioScene3D::WalkSolid> &r_solids);

Dictionary StudioScene3D::object_prop(const Dictionary &p_object) {
	if (StudioScene3D::has_inline_prop(p_object)) {
		return StudioPropBuilder::normalize(p_object["prop"]);
	}
	const String path = StudioPropBuilder::resolve_prop_id(String(p_object.get("prop_id", "")));
	if (!path.is_empty() && path.get_extension().to_lower() != "glb") {
		return StudioPropBuilder::read_prop(path);
	}
	return Dictionary();
}

bool StudioScene3D::object_moves(const Dictionary &p_object) {
	if (String(p_object.get("kind", "")) != "prop_3d") {
		return false;
	}
	const Dictionary prop = object_prop(p_object);
	return !prop.is_empty() && StudioPropBuilder::physics_moves(StudioPropBuilder::resolve_physics(prop, p_object));
}

bool StudioScene3D::has_moving_props(const Dictionary &p_scene) {
	const Array objects = p_scene.get("objects", Array());
	for (int i = 0; i < objects.size(); i++) {
		if (objects[i].get_type() == Variant::DICTIONARY && object_moves(objects[i])) {
			return true;
		}
	}
	return false;
}

// Each moving body carries its object ("studio_object") and normalized prop ("studio_prop") from build().
void StudioScene3D::append_moving_walk_solids(Node3D *p_root, Vector<WalkSolid> &r_solids) {
	if (!p_root) {
		return;
	}
	const Transform3D to_scene = p_root->get_global_transform().affine_inverse();
	for (int i = 0; i < p_root->get_child_count(); i++) {
		Node3D *holder = Object::cast_to<Node3D>(p_root->get_child(i));
		RigidBody3D *body = holder ? StudioPropBuilder::find_body(holder) : nullptr;
		if (!body || !body->has_meta("studio_prop") || !body->is_visible_in_tree()) {
			continue;
		}
		const Dictionary object = body->get_meta("studio_object", Dictionary());
		Transform3D xf = to_scene * body->get_global_transform();
		xf.basis = xf.basis * Basis::from_scale(get_vec3(object, "scale", Vector3(1, 1, 1)));
		_append_prop_solids(object, body->get_meta("studio_prop"), xf, r_solids);
	}
}

bool StudioScene3D::push_moving_props(Node3D *p_root, const Vector3 &p_from, const Vector3 &p_to) {
	if (!p_root) {
		return false;
	}
	bool pushed = false;
	const Transform3D to_scene = p_root->get_global_transform().affine_inverse();
	for (int i = 0; i < p_root->get_child_count(); i++) {
		Node3D *holder = Object::cast_to<Node3D>(p_root->get_child(i));
		RigidBody3D *body = holder ? StudioPropBuilder::find_body(holder) : nullptr;
		if (!body || !body->has_meta("studio_prop") || String(body->get_meta("studio_physics_mode", "")) != "pushable") {
			continue;
		}
		const Dictionary object = body->get_meta("studio_object", Dictionary());
		Transform3D xf = to_scene * body->get_global_transform();
		xf.basis = xf.basis * Basis::from_scale(get_vec3(object, "scale", Vector3(1, 1, 1)));
		Vector<WalkSolid> solids;
		_append_prop_solids(object, body->get_meta("studio_prop"), xf, solids);
		if (probe_walk(solids, p_to, real_t(-1e6)).blocked) {
			pushed = StudioPropBuilder::push_body(body, p_to - p_from) || pushed;
		}
	}
	return pushed;
}

void StudioScene3D::place_object_node(Node3D *p_node, const Dictionary &p_object) {
	if (!p_node) {
		return;
	}
	RigidBody3D *body = StudioPropBuilder::find_body(p_node);
	if (!body || body == p_node) {
		p_node->set_transform(object_transform(p_object));
		return;
	}
	p_node->set_transform(item_transform(p_object));
	body->set_transform(Transform3D());
	body->set_linear_velocity(Vector3());
	body->set_angular_velocity(Vector3());
}

// r_passable is set when the prop itself has collision off, which holds for every object that uses it.
static void _append_walk_solids(const Dictionary &p_object, Vector<StudioScene3D::WalkSolid> &r_solids, bool *r_passable) {
	using namespace StudioScene3D;
	// Transform Prop's collision option (StudioPropMotion): in the area's in-memory copy only, never saved.
	const Variant collision_override = p_object.get("collision_override", Variant());
	if (collision_override.get_type() == Variant::BOOL && !bool(collision_override)) {
		return;
	}
	const bool forced = collision_override.get_type() == Variant::BOOL && bool(collision_override);
	if (String(p_object.get("kind", "")) == "tile_3d") {
		if (forced || p_object.get("has_collision", false).booleanize()) {
			_add_walk_solid(_box_faces(StudioTiles::local_bounds(p_object)), object_transform(p_object), true, r_solids);
		}
		return;
	}
	if (String(p_object.get("kind", "")) == "terrain_3d") {
		if (forced || p_object.get("has_collision", true).booleanize()) {
			WalkSolid solid;
			solid.terrain = StudioTerrain::read_grid(p_object);
			const StudioTerrain::Grid &grid = solid.terrain;
			solid.bounds = AABB(grid.origin + Vector3(-grid.width * 0.5, grid.low, -grid.depth * 0.5), Vector3(grid.width, grid.high - grid.low, grid.depth));
			r_solids.push_back(solid);
		}
		return;
	}
	if (String(p_object.get("kind", "")) != "prop_3d") {
		return;
	}
	const Dictionary prop = object_prop(p_object);
	if (r_passable) {
		*r_passable = !prop.is_empty() && !bool(prop.get("has_collision", true));
	}
	if (!prop.is_empty() && StudioPropBuilder::physics_moves(StudioPropBuilder::resolve_physics(prop, p_object))) {
		return; // It moves: append_moving_walk_solids().
	}
	if (!forced && !prop.is_empty() && !bool(prop.get("has_collision", true))) {
		return;
	}
	_append_prop_solids(p_object, prop, object_transform(p_object), r_solids);
}

// The solids of a prop's parts placed at p_xf (the object's transform, scale included).
static void _append_prop_solids(const Dictionary &p_object, const Dictionary &p_prop, const Transform3D &p_xf, Vector<StudioScene3D::WalkSolid> &r_solids) {
	const Dictionary &prop = p_prop;
	const Transform3D &xf = p_xf;
	if (StudioPropBuilder::is_model_prop(prop)) {
		// A 3D model prop: one box from its stored collision bounds (auto-fitted or custom), pivot applied.
		const AABB box = StudioPropBuilder::model_collision_box(prop);
		if (box.size != Vector3()) {
			const double see_through = StudioPropBuilder::read_opacity(prop) * StudioPropBuilder::read_opacity(p_object);
			_add_walk_solid(_box_faces(box), xf, true, r_solids, see_through >= 0.5);
		}
		return;
	}
	const Array parts = prop.get("parts", Array());
	if (parts.is_empty() && !Array(prop.get("lights", Array())).is_empty()) {
		return; // A prop made only of lights has nothing to bump into.
	}
	if (parts.is_empty()) {
		_add_walk_solid(_box_faces(StudioScene3D::object_local_bounds(p_object)), xf, true, r_solids); // .glb and stand-ins.
		return;
	}
	const Transform3D to_object = xf * Transform3D(Basis(), -StudioPropBuilder::pivot_point(prop));
	for (int i = 0; i < parts.size(); i++) {
		const Dictionary part = parts[i];
		const String shape = String(part.get("shape", "box"));
		const Vector3 half = StudioPropBuilder::part_size(part) * 0.5;
		const Transform3D part_xf = to_object * StudioPropBuilder::part_transform(part);
		const double see_through = double(Dictionary(part.get("material", Dictionary())).get("alpha", 1.0)) * StudioPropBuilder::read_opacity(part) * StudioPropBuilder::read_opacity(prop) * StudioPropBuilder::read_opacity(p_object);
		const bool occludes = see_through >= 0.5; // God rays pass through faint parts.
		const Variant shape_params = part.get("shape_params", Variant());
		if (shape != "box" && StudioPropShapes::handles(shape, half * 2, shape_params)) {
			// The same convex pieces the physics shapes use, so doorways and arches can be walked through.
			for (const StudioPropShapes::Piece &piece : StudioPropShapes::pieces(shape, half * 2, shape_params)) {
				if (piece.type == StudioPropShapes::Piece::BOX) {
					_add_walk_solid(_box_faces(AABB(piece.center - piece.size * 0.5, piece.size)), part_xf, true, r_solids, occludes);
				} else if (piece.type == StudioPropShapes::Piece::CYLINDER) {
					_add_walk_solid(_cylinder_faces(piece.size * 0.5), part_xf * Transform3D(Basis(), piece.center), true, r_solids, occludes);
				} else {
					_add_walk_solid(piece.faces, part_xf, true, r_solids, occludes);
				}
			}
		} else if (shape == "wedge") {
			_add_walk_solid(_wedge_faces(half), part_xf, true, r_solids, occludes);
		} else if (shape == "cylinder") {
			_add_walk_solid(_cylinder_faces(half), part_xf, true, r_solids, occludes);
		} else {
			_add_walk_solid(_box_faces(AABB(-half, half * 2)), part_xf, shape != "sphere" && shape != "cone", r_solids, occludes);
		}
	}
}

void StudioScene3D::append_walk_solids(const Dictionary &p_object, Vector<WalkSolid> &r_solids) {
	_append_walk_solids(p_object, r_solids, nullptr);
}

void StudioScene3D::collect_walk_solids(const Dictionary &p_scene, Vector<WalkSolid> &r_solids) {
	const Array objects = p_scene.get("objects", Array());
	HashSet<String> passable; // prop_ids with collision off, so their repeats aren't looked up again.
	for (int i = 0; i < objects.size(); i++) {
		const Dictionary object = objects[i];
		const Variant collision_override = object.get("collision_override", Variant());
		const bool forced = collision_override.get_type() == Variant::BOOL && bool(collision_override);
		const bool prop = !forced && String(object.get("kind", "")) == "prop_3d";
		const bool inline_prop = prop && has_inline_prop(object);
		if (inline_prop && !Dictionary(object["prop"]).get("has_collision", true).booleanize()) {
			continue;
		}
		const String prop_id = prop && !inline_prop ? String(object.get("prop_id", "")) : String();
		if (!prop_id.is_empty() && passable.has(prop_id)) {
			continue;
		}
		bool is_passable = false;
		_append_walk_solids(object, r_solids, &is_passable);
		if (is_passable && !prop_id.is_empty()) {
			passable.insert(prop_id);
		}
	}
}

// The part of a polygon on one side of the plane axis = p_limit.
static Vector<Vector3> _clip_polygon(const Vector<Vector3> &p_points, int p_axis, real_t p_limit, bool p_keep_greater) {
	Vector<Vector3> out;
	for (int i = 0; i < p_points.size(); i++) {
		const Vector3 a = p_points[i];
		const Vector3 b = p_points[(i + 1) % p_points.size()];
		const real_t da = p_keep_greater ? a[p_axis] - p_limit : p_limit - a[p_axis];
		const real_t db = p_keep_greater ? b[p_axis] - p_limit : p_limit - b[p_axis];
		if (da >= 0) {
			out.push_back(a);
		}
		if ((da >= 0) != (db >= 0)) {
			out.push_back(a.lerp(b, da / (da - db)));
		}
	}
	return out;
}

static bool _point_over_face(const Vector<Vector3> &p_points, real_t p_x, real_t p_z) {
	bool positive = false;
	bool negative = false;
	for (int i = 0; i < p_points.size(); i++) {
		const Vector3 a = p_points[i];
		const Vector3 b = p_points[(i + 1) % p_points.size()];
		const real_t side = (b.x - a.x) * (p_z - a.z) - (b.z - a.z) * (p_x - a.x);
		positive = positive || side > 0.00001;
		negative = negative || side < -0.00001;
	}
	return !(positive && negative);
}

struct StudioWalkTouch {
	real_t bottom = 0;
	real_t top = 0;
	bool standing = false; // The feet's centre is on this solid's slope.
};

StudioScene3D::WalkProbe StudioScene3D::probe_walk(const Vector<WalkSolid> &p_solids, const Vector3 &p_feet, real_t p_floor) {
	const real_t reach = WALK_FOOT_RADIUS - real_t(0.0001); // Touching edges don't count.
	const real_t step_limit = p_feet.y + WALK_STEP_HEIGHT + real_t(0.001);
	const real_t walkable = Math::cos(Math::deg_to_rad(WALK_MAX_SLOPE_DEGREES)) - real_t(0.0001);
	WalkProbe probe;
	const auto add_ground = [&](real_t p_surface, const Vector3 &p_normal = Vector3(0, 1, 0), bool p_terrain = false) {
		if (p_surface <= step_limit && (!probe.has_ground || p_surface > probe.ground)) {
			probe.has_ground = true;
			probe.ground = p_surface;
			probe.normal = p_normal;
			probe.on_terrain = p_terrain;
		}
	};
	// Terrain: the highest collidable patch under the feet's centre stands in for the floor.
	double terrain_y = 0;
	Vector3 terrain_normal;
	const bool over_terrain = terrain_height(p_solids, p_feet.x, p_feet.z, terrain_y, &terrain_normal);
	if (!over_terrain) {
		add_ground(p_floor);
	}
	bool has_edge = false;
	real_t edge = 0; // The highest walkable surface anywhere under the footprint.
	Vector<StudioWalkTouch> touches;
	for (const WalkSolid &solid : p_solids) {
		const Vector3 low = solid.bounds.position;
		const Vector3 high = solid.bounds.get_end();
		if (low.x >= p_feet.x + reach || high.x <= p_feet.x - reach || low.z >= p_feet.z + reach || high.z <= p_feet.z - reach) {
			continue;
		}
		if (solid.terrain.is_valid()) {
			// Each triangle on its own: gentle ones are ground, steep ones are walls.
			Vector<StudioTerrain::Triangle> triangles;
			StudioTerrain::triangles_in(solid.terrain, p_feet.x - reach, p_feet.x + reach, p_feet.z - reach, p_feet.z + reach, triangles);
			for (const StudioTerrain::Triangle &triangle : triangles) {
				Vector<Vector3> clipped;
				clipped.push_back(triangle.a);
				clipped.push_back(triangle.b);
				clipped.push_back(triangle.c);
				clipped = _clip_polygon(clipped, 0, p_feet.x - reach, true);
				clipped = _clip_polygon(clipped, 0, p_feet.x + reach, false);
				clipped = _clip_polygon(clipped, 2, p_feet.z - reach, true);
				clipped = _clip_polygon(clipped, 2, p_feet.z + reach, false);
				if (clipped.size() < 3) {
					continue;
				}
				StudioWalkTouch touch;
				touch.bottom = clipped[0].y;
				touch.top = clipped[0].y;
				for (const Vector3 &point : clipped) {
					touch.bottom = MIN(touch.bottom, point.y);
					touch.top = MAX(touch.top, point.y);
				}
				if (triangle.normal.y < walkable) {
					touches.push_back(touch);
				} else if (touch.top <= step_limit) {
					if (!has_edge || touch.top > edge) {
						has_edge = true;
						edge = touch.top;
					}
					if (triangle.normal.y >= real_t(0.999) && !over_terrain) {
						add_ground(touch.top, triangle.normal, true);
					}
				}
			}
			continue;
		}
		StudioWalkTouch touch;
		bool any = false;
		for (const WalkFace &face : solid.faces) {
			Vector<Vector3> clipped = _clip_polygon(face.points, 0, p_feet.x - reach, true);
			clipped = _clip_polygon(clipped, 0, p_feet.x + reach, false);
			clipped = _clip_polygon(clipped, 2, p_feet.z - reach, true);
			clipped = _clip_polygon(clipped, 2, p_feet.z + reach, false);
			if (clipped.size() < 3) {
				continue;
			}
			real_t face_top = clipped[0].y;
			for (const Vector3 &point : clipped) {
				touch.bottom = any ? MIN(touch.bottom, point.y) : point.y;
				touch.top = any ? MAX(touch.top, point.y) : point.y;
				face_top = MAX(face_top, point.y);
				any = true;
			}
			if (!solid.standable || face.normal.y < walkable) {
				continue;
			}
			if (face_top <= step_limit && (!has_edge || face_top > edge)) {
				has_edge = true;
				edge = face_top;
			}
			if (face.normal.y >= real_t(0.999)) {
				add_ground(face_top); // A flat top: the highest point under the footprint.
			} else if (_point_over_face(face.points, p_feet.x, p_feet.z)) {
				const Vector3 on = face.points[0];
				const real_t height = on.y - (face.normal.x * (p_feet.x - on.x) + face.normal.z * (p_feet.z - on.z)) / face.normal.y;
				if (height <= step_limit) {
					touch.standing = true;
					add_ground(height);
				}
			}
		}
		if (any) {
			touches.push_back(touch);
		}
	}
	if (over_terrain) {
		// Nothing walks under terrain or up a steep face of it; down one is fine.
		const bool steep = terrain_normal.y < walkable;
		if (terrain_y > (steep ? double(p_feet.y) + 0.001 : double(step_limit))) {
			probe.blocked = true;
		}
		add_ground(real_t(terrain_y), terrain_normal, true);
	}
	// Stepping off the side of a slope: no fall until the whole footprint has cleared it.
	const real_t drop = p_feet.y - WALK_STEP_HEIGHT - real_t(0.001);
	if (has_edge && edge >= drop && (!probe.has_ground || probe.ground < drop)) {
		probe.has_ground = true;
		probe.ground = MIN(edge, p_feet.y);
	}
	// The height the body would stand at: the ground when it's within a step, else (falling) where it is.
	const real_t stand = probe.has_ground && probe.ground >= p_feet.y - WALK_STEP_HEIGHT ? probe.ground : p_feet.y;
	for (const StudioWalkTouch &touch : touches) {
		if (!touch.standing && touch.top > step_limit && touch.bottom < stand + WALK_BODY_HEIGHT - real_t(0.001)) {
			probe.blocked = true;
			break;
		}
	}
	return probe;
}

bool StudioScene3D::terrain_height(const Vector<WalkSolid> &p_solids, double p_x, double p_z, double &r_y, Vector3 *r_normal) {
	bool found = false;
	for (const WalkSolid &solid : p_solids) {
		double y = 0;
		Vector3 normal;
		if (solid.terrain.is_valid() && solid.terrain.surface(p_x, p_z, y, normal) && (!found || y > r_y)) {
			found = true;
			r_y = y;
			if (r_normal) {
				*r_normal = normal;
			}
		}
	}
	return found;
}

Vector3 StudioScene3D::lift_to_terrain(const Vector<WalkSolid> &p_solids, const Vector3 &p_point) {
	double y = 0;
	if (terrain_height(p_solids, p_point.x, p_point.z, y) && y > p_point.y) {
		return Vector3(p_point.x, real_t(y), p_point.z);
	}
	return p_point;
}

bool StudioScene3D::ground_snap_enabled(const Dictionary &p_scene, const Dictionary &p_object) {
	if (p_object.has("ground_snap")) {
		return p_object["ground_snap"].booleanize();
	}
	return p_scene.get("ground_snap", false).booleanize();
}

bool StudioScene3D::walk_slide_enabled(const Dictionary &p_scene) {
	return p_scene.get("walk_slide", false).booleanize();
}

Vector3 StudioScene3D::walk_slide_motion(const Vector<WalkSolid> &p_solids, const Vector3 &p_from, const Vector3 &p_motion, real_t p_floor) {
	const Vector3 to = p_from + p_motion;
	const real_t reach = WALK_FOOT_RADIUS - real_t(0.0001);
	const real_t walkable = Math::cos(Math::deg_to_rad(WALK_MAX_SLOPE_DEGREES)) - real_t(0.0001);
	bool found = false;
	real_t best = 0;
	Vector3 wall;
	for (const WalkSolid &solid : p_solids) {
		const Vector3 low = solid.bounds.position;
		const Vector3 high = solid.bounds.get_end();
		if (low.x >= to.x + reach || high.x <= to.x - reach || low.z >= to.z + reach || high.z <= to.z - reach) {
			continue;
		}
		Vector<WalkSolid> one;
		one.push_back(solid);
		if (!probe_walk(one, to, real_t(-1e6)).blocked) {
			continue;
		}
		Vector<WalkFace> faces = solid.faces;
		if (solid.terrain.is_valid()) {
			Vector<StudioTerrain::Triangle> triangles;
			StudioTerrain::triangles_in(solid.terrain, to.x - reach, to.x + reach, to.z - reach, to.z + reach, triangles);
			for (const StudioTerrain::Triangle &triangle : triangles) {
				WalkFace face;
				face.points.push_back(triangle.a);
				face.points.push_back(triangle.b);
				face.points.push_back(triangle.c);
				face.normal = triangle.normal;
				faces.push_back(face);
			}
		}
		for (const WalkFace &face : faces) {
			if (Math::abs(face.normal.y) >= walkable) {
				continue;
			}
			Vector3 out(face.normal.x, 0, face.normal.z);
			const real_t length = out.length();
			if (length < real_t(0.001)) {
				continue;
			}
			out /= length;
			if (p_motion.dot(out) >= real_t(-0.000001)) {
				continue;
			}
			// How far the footprint still is in front of this face: the largest is the one being approached.
			const Vector3 on = face.points[0];
			const real_t gap = (p_from.x - on.x) * out.x + (p_from.z - on.z) * out.z - reach * (Math::abs(out.x) + Math::abs(out.z));
			if (!found || gap > best) {
				found = true;
				best = gap;
				wall = out;
			}
		}
	}
	if (!found) {
		return Vector3();
	}
	const Vector3 along = p_motion - wall * p_motion.dot(wall);
	if (along.length() < WALK_MIN_SLIDE) {
		return Vector3();
	}
	return along + wall * real_t(0.0002); // Just clear of the wall, so rounding doesn't block it again.
}

Vector3 StudioScene3D::ground_walk(const Vector<WalkSolid> &p_solids, const Vector3 &p_from, const Vector3 &p_to, real_t p_floor) {
	const Vector2 flat(p_to.x - p_from.x, p_to.z - p_from.z);
	const int count = CLAMP(int(Math::ceil(flat.length() / WALK_SUBSTEP)), 1, 256);
	real_t height = p_from.y;
	for (int i = 1; i <= count; i++) {
		const real_t at = real_t(i) / real_t(count);
		const Vector3 point = lift_to_terrain(p_solids, Vector3(p_from.x + flat.x * at, height, p_from.z + flat.y * at));
		height = point.y;
		const WalkProbe probe = probe_walk(p_solids, point, p_floor);
		height = probe.has_ground && probe.ground >= height - WALK_STEP_HEIGHT - real_t(0.001) ? probe.ground : p_to.y;
	}
	return Vector3(p_to.x, height, p_to.z);
}

bool StudioScene3D::ground_step(const Vector<WalkSolid> &p_solids, real_t p_floor, Vector3 &r_feet, Vector3 &r_target, real_t p_speed, real_t p_delta) {
	const Vector2 flat(r_target.x - r_feet.x, r_target.z - r_feet.z);
	if (flat.length() <= real_t(0.01)) {
		r_feet = r_feet.move_toward(r_target, p_speed * p_delta);
		return r_feet.distance_to(r_target) < real_t(0.01);
	}
	Vector3 next = r_feet.move_toward(Vector3(r_target.x, r_feet.y, r_target.z), p_speed * p_delta);
	next.y = Math::move_toward(r_feet.y, r_target.y, p_speed * p_delta);
	r_feet = ground_walk(p_solids, r_feet, next, p_floor);
	if (Vector2(r_target.x - r_feet.x, r_target.z - r_feet.z).length() >= real_t(0.01)) {
		return false;
	}
	r_target.y = r_feet.y;
	return true;
}

bool StudioScene3D::read_camera_bounds(const Dictionary &p_scene, Vector2 &r_low, Vector2 &r_high) {
	const Variant value = p_scene.get("camera_bounds", Variant());
	if (value.get_type() != Variant::DICTIONARY) {
		return false;
	}
	const Dictionary bounds = value;
	Vector2 corners[2];
	const char *keys[2] = { "min", "max" };
	for (int i = 0; i < 2; i++) {
		const Variant corner = bounds.get(keys[i], Variant());
		if (corner.get_type() != Variant::ARRAY) {
			return false;
		}
		const Array numbers = corner;
		if (numbers.size() != 2) {
			return false;
		}
		for (int axis = 0; axis < 2; axis++) {
			if (numbers[axis].get_type() != Variant::INT && numbers[axis].get_type() != Variant::FLOAT) {
				return false;
			}
			corners[i][axis] = double(numbers[axis]);
		}
	}
	r_low = corners[0].min(corners[1]);
	r_high = corners[0].max(corners[1]);
	return true;
}

Vector3 StudioScene3D::clamp_camera_point(const Dictionary &p_scene, const Vector3 &p_point) {
	Vector2 low;
	Vector2 high;
	if (!read_camera_bounds(p_scene, low, high)) {
		return p_point;
	}
	return Vector3(CLAMP(p_point.x, low.x, high.x), p_point.y, CLAMP(p_point.z, low.y, high.y));
}

bool StudioScene3D::is_facing(const Variant &p_value) {
	if (p_value.get_type() != Variant::STRING) {
		return false;
	}
	const String facing = p_value;
	return facing == "down" || facing == "up" || facing == "left" || facing == "right";
}

// ---------------------------------------------------------------------------------------------
// Environment and building.

// The colour correction ramp or LUT: null (with a warning) when the path isn't one.
static Ref<Texture> _color_correction(const String &p_path) {
	if (p_path.is_empty()) {
		return Ref<Texture>();
	}
	if (p_path.begins_with("res://") && ResourceLoader::exists(p_path)) {
		const Ref<Resource> resource = ResourceLoader::load(p_path);
		const Ref<Texture3D> lut = resource;
		if (lut.is_valid()) {
			return lut;
		}
		const Ref<GradientTexture1D> ramp = resource;
		if (ramp.is_valid()) {
			return ramp;
		}
	}
	WARN_PRINT(vformat("Color correction \"%s\" is missing or isn't a Texture3D or GradientTexture1D; it is ignored.", p_path));
	return Ref<Texture>();
}

// The optional settings. An environment that names none of them is built exactly as before.
static void _apply_optional_environment(const Ref<Environment> &p_environment, const Dictionary &p_settings) {
	const String ambient = String(p_settings.get("ambient_source", ""));
	if (ambient == "background") {
		p_environment->set_ambient_source(Environment::AMBIENT_SOURCE_BG);
	} else if (ambient == "disabled") {
		p_environment->set_ambient_source(Environment::AMBIENT_SOURCE_DISABLED);
	} else if (ambient == "color") {
		p_environment->set_ambient_source(Environment::AMBIENT_SOURCE_COLOR);
	} else if (ambient == "sky") {
		p_environment->set_ambient_source(Environment::AMBIENT_SOURCE_SKY);
	}
	const String reflected = String(p_settings.get("reflected_light_source", ""));
	if (reflected == "background") {
		p_environment->set_reflection_source(Environment::REFLECTION_SOURCE_BG);
	} else if (reflected == "disabled") {
		p_environment->set_reflection_source(Environment::REFLECTION_SOURCE_DISABLED);
	} else if (reflected == "sky") {
		p_environment->set_reflection_source(Environment::REFLECTION_SOURCE_SKY);
	}

	const Dictionary fog = _block(p_settings, "fog");
	if (p_environment->is_fog_enabled()) {
		if (fog.has("sky_affect")) {
			p_environment->set_fog_sky_affect(_setting(fog, "sky_affect", 1.0, 0.0, 1.0));
		}
		if (fog.has("height")) {
			p_environment->set_fog_height(_setting(fog, "height", 0.0, -1024.0, 1024.0));
		}
		if (fog.has("height_density")) {
			p_environment->set_fog_height_density(_setting(fog, "height_density", 0.0, -16.0, 16.0));
		}
		if (fog.has("depth_curve")) {
			p_environment->set_fog_depth_curve(_setting(fog, "depth_curve", 1.0, 0.05, 16.0));
		}
		if (fog.has("sun_scatter")) {
			p_environment->set_fog_sun_scatter(_setting(fog, "sun_scatter", 0.0, 0.0, 8.0));
		}
		if (fog.has("aerial_perspective")) {
			p_environment->set_fog_aerial_perspective(_setting(fog, "aerial_perspective", 0.0, 0.0, 1.0));
		}
	}

	const Dictionary ssr = _block(p_settings, "ssr");
	if (ssr.get("enabled", false).booleanize()) {
		p_environment->set_ssr_enabled(true);
		p_environment->set_ssr_max_steps(int(_setting(ssr, "max_steps", 64, 32, 512)));
		p_environment->set_ssr_fade_in(_setting(ssr, "fade_in", 0.15, 0.0, 16.0));
		p_environment->set_ssr_fade_out(_setting(ssr, "fade_out", 2.0, 0.0, 128.0));
		p_environment->set_ssr_depth_tolerance(_setting(ssr, "depth_tolerance", 0.5, 0.01, 128.0));
	}
	const Dictionary sdfgi = _block(p_settings, "sdfgi");
	if (sdfgi.get("enabled", false).booleanize()) {
		p_environment->set_sdfgi_enabled(true);
		p_environment->set_sdfgi_cascades(int(_setting(sdfgi, "cascades", 4, 1, 8)));
		p_environment->set_sdfgi_min_cell_size(_setting(sdfgi, "min_cell_size", 0.2, 0.01, 64.0));
		p_environment->set_sdfgi_use_occlusion(sdfgi.get("use_occlusion", false).booleanize());
		p_environment->set_sdfgi_energy(_setting(sdfgi, "energy", 1.0, 0.0, 16.0));
	}
	const Dictionary volumetric = _block(p_settings, "volumetric_fog");
	if (volumetric.get("enabled", false).booleanize()) {
		p_environment->set_volumetric_fog_enabled(true);
		p_environment->set_volumetric_fog_density(_setting(volumetric, "density", 0.02, 0.0, 1.0));
		p_environment->set_volumetric_fog_albedo(Color::html(String(volumetric.get("albedo", "#ffffff"))));
		p_environment->set_volumetric_fog_emission(Color::html(String(volumetric.get("emission", "#000000"))));
		p_environment->set_volumetric_fog_emission_energy(_setting(volumetric, "emission_energy", 1.0, 0.0, 1024.0));
		p_environment->set_volumetric_fog_anisotropy(_setting(volumetric, "anisotropy", 0.2, -0.9, 0.9));
		p_environment->set_volumetric_fog_length(_setting(volumetric, "length", 64.0, 0.5, 1024.0));
		p_environment->set_volumetric_fog_ambient_inject(_setting(volumetric, "ambient_inject", 0.0, 0.0, 16.0));
		p_environment->set_volumetric_fog_sky_affect(_setting(volumetric, "sky_affect", 1.0, 0.0, 1.0));
		p_environment->set_volumetric_fog_detail_spread(_setting(volumetric, "detail_spread", 2.0, 0.5, 6.0));
	}
	const Dictionary adjustments = _block(p_settings, "adjustments");
	if (adjustments.get("enabled", false).booleanize()) {
		p_environment->set_adjustment_enabled(true);
		p_environment->set_adjustment_brightness(_setting(adjustments, "brightness", 1.0, 0.0, 8.0));
		p_environment->set_adjustment_contrast(_setting(adjustments, "contrast", 1.0, 0.0, 8.0));
		p_environment->set_adjustment_saturation(_setting(adjustments, "saturation", 1.0, 0.0, 8.0));
		const Ref<Texture> correction = _color_correction(String(adjustments.get("color_correction", "")));
		if (correction.is_valid()) {
			p_environment->set_adjustment_color_correction(correction);
		}
	}
}

Ref<CameraAttributesPractical> StudioScene3D::make_camera_attributes(const Dictionary &p_scene) {
	const Dictionary dof = _block(_block(p_scene, "camera"), "dof");
	const Dictionary near_side = _block(dof, "near");
	const Dictionary far_side = _block(dof, "far");
	const bool near_on = near_side.get("enabled", false).booleanize();
	const bool far_on = far_side.get("enabled", false).booleanize();
	Ref<CameraAttributesPractical> attributes;
	if (!near_on && !far_on) {
		return attributes;
	}
	attributes.instantiate();
	attributes->set_dof_blur_near_enabled(near_on);
	attributes->set_dof_blur_near_distance(_setting(near_side, "distance", 5.0, 0.01, 8192.0));
	attributes->set_dof_blur_near_transition(_setting(near_side, "transition", 2.0, 0.0, 8192.0));
	attributes->set_dof_blur_far_enabled(far_on);
	attributes->set_dof_blur_far_distance(_setting(far_side, "distance", 13.0, 0.01, 8192.0));
	attributes->set_dof_blur_far_transition(_setting(far_side, "transition", 6.0, 0.0, 8192.0));
	attributes->set_dof_blur_amount(_setting(dof, "amount", 0.06, 0.0, 1.0));
	return attributes;
}

Ref<Environment> StudioScene3D::make_environment(const Dictionary &p_scene) {
	const Dictionary settings = p_scene.get("environment", Dictionary());
	const Dictionary fog = settings.get("fog", Dictionary());
	const Dictionary sky_settings = settings.get("sky", Dictionary());
	const Dictionary glow = settings.get("glow", Dictionary());
	Ref<Environment> environment;
	environment.instantiate();
	environment->set_bg_color(Color::html(String(settings.get("background_color", "#2a2f3d"))));
	if (bool(sky_settings.get("enabled", false))) {
		// A gradient sky; the ground half fades from the horizon colour to ground_color.
		Ref<ProceduralSkyMaterial> sky_material;
		sky_material.instantiate();
		const Color horizon = Color::html(String(sky_settings.get("horizon_color", "#c9d6e8")));
		sky_material->set_sky_top_color(Color::html(String(sky_settings.get("top_color", "#3b5b8c"))));
		sky_material->set_sky_horizon_color(horizon);
		sky_material->set_ground_horizon_color(horizon);
		sky_material->set_ground_bottom_color(Color::html(String(sky_settings.get("ground_color", "#2a2a2a"))));
		sky_material->set_sky_energy_multiplier(double(sky_settings.get("energy", 1.0)));
		Ref<Sky> sky;
		sky.instantiate();
		sky->set_material(sky_material);
		environment->set_sky(sky);
		environment->set_background(Environment::BG_SKY);
	} else {
		environment->set_background(Environment::BG_COLOR);
	}
	// Ambient light stays the scene's ambient_color either way, so presets control it exactly.
	const bool sky_radiance = bool(sky_settings.get("enabled", false)) && settings.get("sky_radiance", false).booleanize();
	environment->set_ambient_source(sky_radiance ? Environment::AMBIENT_SOURCE_SKY : Environment::AMBIENT_SOURCE_COLOR);
	environment->set_ambient_light_color(Color::html(String(settings.get("ambient_color", "#a0a8c0"))));
	environment->set_ambient_light_energy(double(settings.get("ambient_energy", 0.6)));
	const bool fog_on = bool(fog.get("enabled", false));
	environment->set_fog_enabled(fog_on);
	if (fog_on) {
		const bool linear = String(fog.get("mode", "exponential")) == "linear";
		environment->set_fog_mode(linear ? Environment::FOG_MODE_DEPTH : Environment::FOG_MODE_EXPONENTIAL);
		environment->set_fog_light_color(Color::html(String(fog.get("color", "#8a8f9a"))));
		environment->set_fog_density(double(fog.get("density", 0.02)));
		environment->set_fog_depth_begin(double(fog.get("start", 8.0)));
		environment->set_fog_depth_end(double(fog.get("end", 40.0)));
	}
	const bool glow_on = bool(glow.get("enabled", false));
	environment->set_glow_enabled(glow_on);
	if (glow_on) {
		environment->set_glow_intensity(double(glow.get("intensity", 0.8)));
		environment->set_glow_strength(double(glow.get("strength", 1.0)));
		environment->set_glow_bloom(double(glow.get("bloom", 0.0)));
		environment->set_glow_hdr_bleed_threshold(double(glow.get("hdr_threshold", 1.0)));
	}
	// Tonemapping: "linear" when the file omits it.
	const String tonemap_mode = String(settings.get("tonemap_mode", "linear"));
	Environment::ToneMapper tone_mapper = Environment::TONE_MAPPER_LINEAR;
	if (tonemap_mode == "filmic") {
		tone_mapper = Environment::TONE_MAPPER_FILMIC;
	} else if (tonemap_mode == "aces") {
		tone_mapper = Environment::TONE_MAPPER_ACES;
	} else if (tonemap_mode == "agx") {
		tone_mapper = Environment::TONE_MAPPER_AGX;
	}
	environment->set_tonemapper(tone_mapper);
	environment->set_tonemap_exposure(CLAMP(double(settings.get("tonemap_exposure", 1.0)), 0.1, 4.0));
	const Dictionary ssao = settings.get("ssao", Dictionary());
	const bool ssao_on = bool(ssao.get("enabled", false));
	environment->set_ssao_enabled(ssao_on);
	if (ssao_on) {
		environment->set_ssao_radius(CLAMP(double(ssao.get("radius", 1.0)), 0.01, 16.0));
		environment->set_ssao_intensity(CLAMP(double(ssao.get("intensity", 2.0)), 0.0, 16.0));
	}
	const Dictionary ssil = settings.get("ssil", Dictionary());
	const bool ssil_on = bool(ssil.get("enabled", false));
	environment->set_ssil_enabled(ssil_on);
	if (ssil_on) {
		environment->set_ssil_radius(CLAMP(double(ssil.get("radius", 5.0)), 0.01, 16.0));
		environment->set_ssil_intensity(CLAMP(double(ssil.get("intensity", 1.0)), 0.0, 16.0));
	}
	_apply_optional_environment(environment, settings);
	return environment;
}

static Ref<StandardMaterial3D> _line_material() {
	Ref<StandardMaterial3D> mat;
	mat.instantiate();
	mat->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	mat->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	mat->set_flag(BaseMaterial3D::FLAG_DISABLE_DEPTH_TEST, true);
	mat->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	mat->set_render_priority(50);
	return mat;
}

static void _line(const Ref<ImmediateMesh> &p_mesh, const Vector3 &p_from, const Vector3 &p_to, const Color &p_color) {
	p_mesh->surface_set_color(p_color);
	p_mesh->surface_add_vertex(p_from);
	p_mesh->surface_set_color(p_color);
	p_mesh->surface_add_vertex(p_to);
}

static void _line_box(const Ref<ImmediateMesh> &p_mesh, const AABB &p_box, const Color &p_color) {
	for (int i = 0; i < 8; i++) {
		for (int bit = 1; bit <= 4; bit <<= 1) {
			const int j = i ^ bit;
			if (j > i) {
				_line(p_mesh, p_box.get_endpoint(i), p_box.get_endpoint(j), p_color);
			}
		}
	}
}

// A small camera body and its 16:9 view frustum, in the camera's own space (it looks down -Z).
static void _camera_lines(const Ref<ImmediateMesh> &p_mesh, real_t p_fov, const Color &p_color, real_t p_depth, real_t p_body) {
	_line_box(p_mesh, AABB(Vector3(-0.5, -0.35, 0) * p_body, Vector3(1, 0.7, 1.0) * p_body), p_color);
	const real_t half_h = Math::tan(Math::deg_to_rad(p_fov * 0.5)) * p_depth;
	const real_t half_w = half_h * 16.0 / 9.0;
	const Vector3 corners[4] = { Vector3(-half_w, -half_h, -p_depth), Vector3(half_w, -half_h, -p_depth), Vector3(half_w, half_h, -p_depth), Vector3(-half_w, half_h, -p_depth) };
	for (int i = 0; i < 4; i++) {
		_line(p_mesh, Vector3(), corners[i], p_color);
		_line(p_mesh, corners[i], corners[(i + 1) % 4], p_color);
	}
}

static MeshInstance3D *_make_lines(const Transform3D &p_xf, const Ref<ImmediateMesh> &p_mesh) {
	MeshInstance3D *instance = memnew(MeshInstance3D);
	instance->set_mesh(p_mesh);
	instance->set_material_override(_line_material());
	instance->set_transform(p_xf);
	instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	instance->set_meta(SNAME("studio_helper"), true); // Editor outline: the Outlines toggle and Fullscreen hide it.
	return instance;
}

static Color _trigger_color(const String &p_type) {
	if (p_type == "exit") {
		return Color(0.2, 0.9, 1.0);
	}
	if (p_type == "event") {
		return Color(1.0, 0.6, 0.15);
	}
	return Color(1.0, 1.0, 0.3);
}

void StudioScene3D::set_god_ray_color(Node3D *p_light, const Color &p_color) {
	StudioGodRays::set_color(p_light, p_color);
}

static constexpr const char *SPRITE_KEYS[] = { "shaded", "cast_shadow", "double_sided", "alpha_cut", "alpha_threshold", "mipmaps", "render_priority", "sorting_offset", "ground_offset_px", "billboard_pivot", "highlight", "highlight_color" };

static double _sprite_number(const Dictionary &p_settings, const char *p_key, double p_default, double p_min, double p_max) {
	const Variant value = p_settings.get(p_key, p_default);
	const double number = (value.get_type() == Variant::INT || value.get_type() == Variant::FLOAT) ? double(value) : p_default;
	return CLAMP(number, p_min, p_max);
}

static String _sprite_choice(const Dictionary &p_settings, const char *p_key, const Vector<String> &p_choices) {
	const String value = String(p_settings.get(p_key, p_choices[0]));
	return p_choices.has(value) ? value : p_choices[0];
}

Dictionary StudioScene3D::sprite_settings(const Dictionary &p_object, const Dictionary &p_record) {
	const Variant block = p_record.get("sprite3d", Variant());
	const Dictionary record = block.get_type() == Variant::DICTIONARY ? Dictionary(block) : Dictionary();
	Dictionary merged;
	for (const char *key : SPRITE_KEYS) {
		if (p_object.has(key)) {
			merged[key] = p_object[key];
		} else if (record.has(key)) {
			merged[key] = record[key];
		}
	}
	Dictionary settings;
	settings["shaded"] = merged.get("shaded", true).booleanize();
	settings["cast_shadow"] = merged.get("cast_shadow", true).booleanize();
	settings["double_sided"] = merged.get("double_sided", true).booleanize();
	settings["mipmaps"] = merged.get("mipmaps", false).booleanize();
	settings["alpha_cut"] = _sprite_choice(merged, "alpha_cut", { "discard", "opaque_prepass", "disabled" });
	settings["alpha_threshold"] = _sprite_number(merged, "alpha_threshold", 0.5, 0.0, 1.0);
	settings["render_priority"] = int(_sprite_number(merged, "render_priority", 0, -128, 127));
	settings["sorting_offset"] = _sprite_number(merged, "sorting_offset", 0.0, -1000.0, 1000.0);
	settings["ground_offset_px"] = _sprite_number(merged, "ground_offset_px", 0.0, -512.0, 512.0);
	settings["billboard_pivot"] = _sprite_choice(merged, "billboard_pivot", { "center", "feet" });
	settings["highlight"] = _sprite_choice(merged, "highlight", { "none", "hover", "interact", "always" });
	settings["highlight_color"] = String(merged.get("highlight_color", "#ffe66dff"));
	return settings;
}

Dictionary StudioScene3D::character_record(const Dictionary &p_object) {
	const String id = String(p_object.get("character_id", ""));
	if (id.is_empty()) {
		return Dictionary();
	}
	const Variant record = load_characters().get(id, Variant());
	return record.get_type() == Variant::DICTIONARY ? Dictionary(record) : Dictionary();
}

double StudioScene3D::sprite_pixel_size(const Dictionary &p_object) {
	const Variant value = p_object.get("pixel_size", Variant());
	double size = SPRITE_PIXEL_SIZE;
	if (value.get_type() == Variant::INT || value.get_type() == Variant::FLOAT) {
		size = double(value);
	} else if (value.get_type() == Variant::STRING && String(value).is_valid_float()) {
		size = String(value).to_float();
	}
	return MAX(size, 0.0001);
}

void StudioScene3D::configure_sprite(Sprite3D *p_sprite, bool p_nearest, const Dictionary &p_settings) {
	const Dictionary settings = p_settings.is_empty() ? sprite_settings(Dictionary()) : p_settings;
	const String cut = settings["alpha_cut"];
	const SpriteBase3D::AlphaCutMode mode = cut == "disabled" ? SpriteBase3D::ALPHA_CUT_DISABLED : (cut == "opaque_prepass" ? SpriteBase3D::ALPHA_CUT_OPAQUE_PREPASS : SpriteBase3D::ALPHA_CUT_DISCARD);
	p_sprite->set_meta("studio_alpha_cut", int(mode));
	p_sprite->set_meta("studio_ground_offset_px", settings["ground_offset_px"]);
	p_sprite->set_meta("studio_pivot_feet", String(settings["billboard_pivot"]) == "feet");
	p_sprite->set_layer_mask(SPRITE_LAYER);
	// Opaque pixels write depth, so god rays fade against them; the rest of the quad is thrown away.
	p_sprite->set_alpha_cut_mode(mode);
	p_sprite->set_alpha_scissor_threshold(settings["alpha_threshold"]);
	const bool mipmaps = settings["mipmaps"];
	p_sprite->set_texture_filter(p_nearest ? (mipmaps ? StandardMaterial3D::TEXTURE_FILTER_NEAREST_WITH_MIPMAPS : StandardMaterial3D::TEXTURE_FILTER_NEAREST) : StandardMaterial3D::TEXTURE_FILTER_LINEAR_WITH_MIPMAPS);
	p_sprite->set_draw_flag(SpriteBase3D::FLAG_SHADED, settings["shaded"]);
	p_sprite->set_draw_flag(SpriteBase3D::FLAG_DOUBLE_SIDED, settings["double_sided"]);
	p_sprite->set_cast_shadows_setting(bool(settings["cast_shadow"]) ? GeometryInstance3D::SHADOW_CASTING_SETTING_ON : GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	p_sprite->set_render_priority(settings["render_priority"]);
	p_sprite->set_sorting_offset(settings["sorting_offset"]);
	StudioSpriteOutline::apply(p_sprite, settings["highlight"], Color::from_string(settings["highlight_color"], Color(1, 0.9, 0.43)));
}

void StudioScene3D::anchor_sprite(Sprite3D *p_sprite, real_t p_height_px, const Vector3 &p_base) {
	const real_t sink = p_sprite->get_meta("studio_ground_offset_px", 0.0);
	if (bool(p_sprite->get_meta("studio_pivot_feet", false))) {
		p_sprite->set_offset(Point2(0, p_height_px * 0.5 - sink));
		p_sprite->set_position(p_base);
	} else {
		p_sprite->set_offset(Point2());
		p_sprite->set_position(p_base + Vector3(0, (p_height_px * 0.5 - sink) * p_sprite->get_pixel_size(), 0));
	}
}

SpriteBase3D::AlphaCutMode StudioScene3D::configured_alpha_cut(const Sprite3D *p_sprite) {
	return SpriteBase3D::AlphaCutMode(int(p_sprite->get_meta("studio_alpha_cut", int(SpriteBase3D::ALPHA_CUT_DISCARD))));
}

static constexpr int SHADOW_PIXELS = 16;
static constexpr real_t SHADOW_SIZE = real_t(0.7); // Metres across.
static constexpr real_t SHADOW_ALPHA = real_t(0.45);
static constexpr real_t SHADOW_LIFT = real_t(0.015); // Above the surface, against z-fighting.

bool StudioScene3D::has_character_shadows(const Dictionary &p_scene) {
	return p_scene.get("character_shadows", true).booleanize();
}

MeshInstance3D *StudioScene3D::make_character_shadow() {
	Ref<Image> image = Image::create_empty(SHADOW_PIXELS, SHADOW_PIXELS, false, Image::FORMAT_RGBA8);
	const real_t radius = SHADOW_PIXELS * real_t(0.5);
	for (int y = 0; y < SHADOW_PIXELS; y++) {
		for (int x = 0; x < SHADOW_PIXELS; x++) {
			const bool inside = Vector2(x + 0.5 - radius, y + 0.5 - radius).length() <= radius;
			image->set_pixel(x, y, Color(0, 0, 0, inside ? SHADOW_ALPHA : real_t(0)));
		}
	}
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	material->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, ImageTexture::create_from_image(image));
	material->set_texture_filter(BaseMaterial3D::TEXTURE_FILTER_NEAREST);
	material->set_render_priority(-1); // Under the other see-through things.
	Ref<QuadMesh> quad;
	quad.instantiate();
	quad->set_size(Size2(SHADOW_SIZE, SHADOW_SIZE));
	quad->set_orientation(PlaneMesh::FACE_Y);
	MeshInstance3D *shadow = memnew(MeshInstance3D);
	shadow->set_name("Shadow");
	shadow->set_layer_mask(SPRITE_LAYER); // With the sprites: decals skip it.
	shadow->set_mesh(quad);
	shadow->set_material_override(material);
	shadow->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	shadow->set_position(Vector3(0, SHADOW_LIFT, 0));
	return shadow;
}

real_t StudioScene3D::shadow_height(const Vector<WalkSolid> &p_solids, const Vector3 &p_feet, real_t p_floor) {
	const WalkProbe probe = probe_walk(p_solids, p_feet, p_floor);
	return (probe.has_ground ? probe.ground : p_floor) + SHADOW_LIFT;
}

void StudioScene3D::place_character_shadow(Node3D *p_character, const Vector<WalkSolid> &p_solids, real_t p_floor) {
	Node3D *shadow = p_character ? Object::cast_to<Node3D>(p_character->get_node_or_null(NodePath("Shadow"))) : nullptr;
	if (!shadow) {
		return;
	}
	const Vector3 feet = p_character->get_position();
	const WalkProbe probe = probe_walk(p_solids, feet, p_floor);
	if (probe.has_ground && probe.on_terrain && probe.normal.y < real_t(0.9999)) {
		// On a slope the shadow lies along the surface, lifted along its normal, and further where the ground
		// bends up under one of its corners.
		const Vector3 normal = probe.normal;
		const Vector3 centre(feet.x, probe.ground, feet.z);
		const Basis tilt = Basis(Quaternion(Vector3(0, 1, 0), normal));
		real_t lift = SHADOW_LIFT;
		for (int corner = 0; corner < 4; corner++) {
			const Vector3 at = centre + tilt.xform(Vector3(corner & 1 ? 0.5 : -0.5, 0, corner & 2 ? 0.5 : -0.5) * SHADOW_SIZE);
			double y = 0;
			if (terrain_height(p_solids, at.x, at.z, y)) {
				lift = MAX(lift, real_t((y - at.y) * normal.y) + SHADOW_LIFT);
			}
		}
		lift = MIN(lift, real_t(0.3));
		const Basis parent = p_character->get_transform().basis;
		if (Math::abs(parent.determinant()) > real_t(0.000001)) {
			const Basis inverse = parent.inverse();
			shadow->set_transform(Transform3D(inverse * tilt, inverse.xform(centre + normal * lift - feet)));
			shadow->set_meta(SNAME("studio_tilted"), true);
			return;
		}
	}
	if (shadow->has_meta(SNAME("studio_tilted"))) {
		shadow->set_transform(Transform3D());
		shadow->remove_meta(SNAME("studio_tilted"));
	}
	const real_t scale = p_character->get_scale().y;
	Vector3 local = shadow->get_position();
	local.y = ((probe.has_ground ? probe.ground : p_floor) + SHADOW_LIFT - feet.y) / (Math::is_zero_approx(scale) ? real_t(1) : scale);
	shadow->set_position(local);
}

// p_batched: a tile drawn by a TileBatch, so its holder gets no mesh of its own.
// p_physics: StudioPropBuilder::PhysicsState for moving props; ACTIVE also gives solid static props a body.
static Node3D *_build_object(const Dictionary &p_object, bool p_editor, const Dictionary &p_scene, bool p_batched = false, int p_physics = StudioPropBuilder::PHYSICS_FROZEN, bool p_static_bodies = false) {
	const String kind = String(p_object.get("kind", "prop_3d"));
	Node3D *holder = memnew(Node3D);
	const String object_name = String(p_object.get("name", ""));
	holder->set_name(object_name.is_empty() ? kind : object_name);
	holder->set_meta(SNAME("studio_object_id"), String(p_object.get("id", "")));
	holder->set_transform(StudioScene3D::object_transform(p_object));

	if (kind == "prop_3d") {
		StudioPropBuilder::Options prop_options;
		prop_options.physics = StudioPropBuilder::PhysicsState(p_physics);
		prop_options.physics_override = p_object;
		prop_options.scale = StudioScene3D::get_vec3(p_object, "scale", Vector3(1, 1, 1));
		prop_options.collision = p_static_bodies;
		Node3D *prop = nullptr;
		if (!StudioScene3D::has_inline_prop(p_object)) {
			prop = StudioPropBuilder::build_by_id(String(p_object.get("prop_id", "")), prop_options);
		} else if (!Array(Dictionary(p_object["prop"])["parts"]).is_empty() || !Array(Dictionary(p_object["prop"]).get("lights", Array())).is_empty() || StudioPropBuilder::is_model_prop(p_object["prop"])) {
			prop = StudioPropBuilder::build(p_object["prop"], prop_options); // Phase 2: parts stored on the object.
		}
		if (RigidBody3D *body = Object::cast_to<RigidBody3D>(prop)) {
			// A body can't be scaled: the holder keeps position and rotation, the parts carry the scale.
			holder->set_transform(StudioScene3D::item_transform(p_object));
			body->set_meta("studio_object", p_object.duplicate());
			body->set_meta("studio_prop", StudioScene3D::object_prop(p_object));
		}
		if (prop) {
			holder->add_child(prop);
		} else {
			Ref<BoxMesh> box; // Missing prop: a magenta stand-in.
			box.instantiate();
			box->set_size(Vector3(0.5, 0.5, 0.5));
			Ref<StandardMaterial3D> mat;
			mat.instantiate();
			mat->set_albedo(Color(1, 0, 1));
			mat->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
			MeshInstance3D *stand_in = memnew(MeshInstance3D);
			stand_in->set_mesh(box);
			stand_in->set_material_override(mat);
			stand_in->set_position(Vector3(0, 0.25, 0));
			holder->add_child(stand_in);
		}
	} else if (kind == "trigger_3d") {
		const Vector3 size = StudioScene3D::get_vec3(p_object, "size", Vector3(1, 2, 1)).maxf(0.05);
		Area3D *area = memnew(Area3D);
		area->set_name("Area");
		CollisionShape3D *collision = memnew(CollisionShape3D);
		Ref<BoxShape3D> shape;
		shape.instantiate();
		shape->set_size(size);
		collision->set_shape(shape);
		area->add_child(collision);
		holder->add_child(area);
		if (p_editor) {
			Ref<ImmediateMesh> lines;
			lines.instantiate();
			lines->surface_begin(Mesh::PRIMITIVE_LINES);
			_line_box(lines, AABB(-size * 0.5, size), _trigger_color(String(p_object.get("trigger_type", "event"))));
			lines->surface_end();
			holder->add_child(_make_lines(Transform3D(), lines));
		}
	} else if (kind == "crowd_zone_3d") {
		if (p_editor) {
			const Vector3 size = StudioScene3D::get_vec3(p_object, "size", Vector3(6, 2, 3)).maxf(0.05);
			Ref<ImmediateMesh> lines;
			lines.instantiate();
			lines->surface_begin(Mesh::PRIMITIVE_LINES);
			_line_box(lines, AABB(-size * 0.5, size), Color(0.45, 1.0, 0.55));
			// The walking axis (X), along the floor of the box.
			_line(lines, Vector3(-size.x * 0.5, -size.y * 0.5, 0), Vector3(size.x * 0.5, -size.y * 0.5, 0), Color(0.45, 1.0, 0.55));
			lines->surface_end();
			holder->add_child(_make_lines(Transform3D(), lines));
		}
	} else if (kind == "reflection_probe") {
		const Vector3 size = StudioScene3D::get_vec3(p_object, "size", Vector3(8, 4, 8)).maxf(0.1);
		ReflectionProbe *probe = memnew(ReflectionProbe);
		probe->set_name("Probe");
		probe->set_size(size);
		probe->set_intensity(_setting(p_object, "intensity", 1.0, 0.0, 1.0));
		probe->set_max_distance(_setting(p_object, "max_distance", 0.0, 0.0, 16384.0));
		probe->set_enable_box_projection(p_object.get("box_projection", true).booleanize());
		probe->set_as_interior(p_object.get("interior", false).booleanize());
		probe->set_enable_shadows(p_object.get("enable_shadows", false).booleanize());
		probe->set_update_mode(String(p_object.get("update_mode", "once")) == "always" ? ReflectionProbe::UPDATE_ALWAYS : ReflectionProbe::UPDATE_ONCE);
		holder->add_child(probe);
		if (p_editor) {
			Ref<ImmediateMesh> lines;
			lines.instantiate();
			lines->surface_begin(Mesh::PRIMITIVE_LINES);
			_line_box(lines, AABB(-size * 0.5, size), Color(0.45, 0.75, 1.0));
			lines->surface_end();
			holder->add_child(_make_lines(Transform3D(), lines));
		}
	} else if (kind == "decal_3d") {
		const Vector3 size = StudioScene3D::get_vec3(p_object, "size", Vector3(1, 1, 1)).maxf(0.01).minf(500);
		holder->add_child(_make_decal(p_object, size));
		if (p_editor) {
			Ref<ImmediateMesh> lines;
			lines.instantiate();
			lines->surface_begin(Mesh::PRIMITIVE_LINES);
			const Color color(1.0, 0.6, 0.3);
			_line_box(lines, AABB(-size * 0.5, size), color);
			// The arrow points where it projects (local -Y).
			const real_t tip = -size.y * 0.5;
			const real_t head = MIN(size.x, size.z) * 0.12;
			_line(lines, Vector3(0, size.y * 0.5, 0), Vector3(0, tip, 0), color);
			_line(lines, Vector3(0, tip, 0), Vector3(-head, tip + head, 0), color);
			_line(lines, Vector3(0, tip, 0), Vector3(head, tip + head, 0), color);
			lines->surface_end();
			holder->add_child(_make_lines(Transform3D(), lines));
		}
	} else if (kind == "scatter_3d") {
		// The instances are added by fill_scatter(), once the scene's walk solids are known.
		if (p_editor) {
			const Vector3 size = StudioScene3D::get_vec3(p_object, "size", Vector3(6, 2, 6)).maxf(0.05);
			const Color color(0.6, 0.9, 0.35);
			Ref<ImmediateMesh> lines;
			lines.instantiate();
			lines->surface_begin(Mesh::PRIMITIVE_LINES);
			if (String(p_object.get("region_shape", "rect")) == "circle") {
				for (int i = 0; i < 32; i++) {
					const double a = Math::TAU * i / 32.0;
					const double b = Math::TAU * (i + 1) / 32.0;
					for (const double y : { -0.5, 0.5 }) {
						_line(lines, Vector3(Math::cos(a) * size.x * 0.5, y * size.y, Math::sin(a) * size.z * 0.5), Vector3(Math::cos(b) * size.x * 0.5, y * size.y, Math::sin(b) * size.z * 0.5), color);
					}
				}
			} else {
				_line_box(lines, AABB(-size * 0.5, size), color);
			}
			// The origin marker, which is what a click selects.
			_line_box(lines, AABB(Vector3(-0.2, -0.2, -0.2), Vector3(0.4, 0.4, 0.4)), color);
			lines->surface_end();
			holder->add_child(_make_lines(Transform3D(), lines));
		}
	} else if (kind == "terrain_3d") {
		StudioTerrain::build(holder, p_object, p_static_bodies);
	} else if (kind == "tile_3d") {
		if (!p_batched) {
			holder->add_child(StudioTiles::make_tile(p_object));
		}
	} else {
		bool placeholder = false;
		const Ref<Texture2D> texture = _object_texture(p_object, placeholder);
		const double pixel = StudioScene3D::sprite_pixel_size(p_object);
		Sprite3D *sprite = nullptr;
		if (StudioScene3D::is_sprite_media(p_object)) {
			StudioSpriteMedia *animated = memnew(StudioSpriteMedia);
			animated->setup(int(p_object.get("media_hframes", 1)), int(p_object.get("media_vframes", 1)), StudioScene3D::sprite_media_cells(p_object), real_t(MAX(double(p_object.get("media_fps", 8)), 1.0)), bool(p_object.get("media_loop", true)));
			sprite = animated;
		} else {
			sprite = memnew(Sprite3D);
		}
		sprite->set_name("Sprite");
		sprite->set_texture(texture);
		sprite->set_pixel_size(pixel);
		const String billboard = String(p_object.get("billboard_mode", "fixed_y"));
		sprite->set_billboard_mode(billboard == "enabled" ? StandardMaterial3D::BILLBOARD_ENABLED : (billboard == "fixed_y" ? StandardMaterial3D::BILLBOARD_FIXED_Y : StandardMaterial3D::BILLBOARD_DISABLED));
		StudioScene3D::configure_sprite(sprite, bool(p_object.get("filter_nearest", true)), StudioScene3D::sprite_settings(p_object, StudioScene3D::character_record(p_object)));
		sprite->set_centered(true);
		StudioScene3D::anchor_sprite(sprite, _media_cell_size(p_object, Size2(texture->get_width(), texture->get_height())).y); // Feet at the object's origin.
		// Milestone 3 QoL: an NPC without a texture shows its character's idle frame.
		Ref<Texture2D> sheet;
		Rect2 region;
		bool mirror = false;
		if (_npc_frame(p_object, p_scene, sheet, region, mirror)) {
			sprite->set_texture(sheet);
			sprite->set_region_enabled(true);
			sprite->set_region_rect(region);
			sprite->set_flip_h(mirror);
			StudioScene3D::anchor_sprite(sprite, region.size.y);
		}
		holder->add_child(sprite);
		if ((kind == "npc" || kind == "player_spawn") && StudioScene3D::has_character_shadows(p_scene)) {
			holder->add_child(StudioScene3D::make_character_shadow());
		}
	}
	if (kind != "trigger_3d" && kind != "crowd_zone_3d" && kind != "reflection_probe" && kind != "decal_3d" && kind != "scatter_3d" && kind != "terrain_3d") {
		const real_t opacity = StudioPropBuilder::read_opacity(p_object);
		const uint64_t tint_start = StudioScene3D::prop_times ? StudioEditTiming::now() : 0;
		StudioPropBuilder::apply_opacity(holder, opacity);
		if (StudioScene3D::prop_times) {
			StudioScene3D::prop_times->tint += StudioEditTiming::now() - tint_start;
		}
		if (GeometryInstance3D *shadow = Object::cast_to<GeometryInstance3D>(holder->get_node_or_null(NodePath("Shadow")))) {
			shadow->set_transparency(1.0 - opacity);
		}
	}
	return holder;
}

Ref<Material> StudioScene3D::scatter_material(const Dictionary &p_object, const AABB &p_bounds) {
	const String source = StudioFoliage::scatter_settings(p_object)["source"];
	Dictionary material = StudioPropBuilder::effective_material(StudioPropBuilder::normalize_material(p_object.get("material", Variant())));
	if (!material.has("foliage")) {
		// Sways unless the material's own foliage block says otherwise.
		material = material.duplicate();
		Dictionary block = StudioFoliage::default_block(StudioFoliage::builtin_mode(source));
		block["enabled"] = true;
		material["foliage"] = block;
	}
	if (Dictionary(material["foliage"]).get("enabled", false).booleanize()) {
		return StudioFoliage::make_material(material, String(), p_bounds);
	}
	const Ref<StandardMaterial3D> plain = StudioPropBuilder::make_standard_material(material, true);
	plain->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	plain->set_flag(BaseMaterial3D::FLAG_SRGB_VERTEX_COLOR, true);
	return plain;
}

Ref<ArrayMesh> StudioScene3D::scatter_prop_mesh(const String &p_prop_id, String &r_error) {
	const String path = StudioPropBuilder::resolve_prop_id(p_prop_id);
	if (path.is_empty()) {
		r_error = "it wasn't found";
		return Ref<ArrayMesh>();
	}
	if (path.get_extension().to_lower() != "glb") {
		const Dictionary prop = StudioPropBuilder::read_prop(path);
		if (prop.is_empty()) {
			r_error = "it can't be read";
			return Ref<ArrayMesh>();
		}
		if (StudioPropBuilder::is_model_prop(prop) && StudioPropBuilder::model_bounds(prop["model_path"], Dictionary(), String(prop.get("node_path", ""))).size == Vector3()) {
			r_error = "its model can't be loaded";
			return Ref<ArrayMesh>();
		}
	}
	Node3D *node = StudioPropBuilder::build_by_id(p_prop_id);
	if (!node) {
		r_error = "it can't be built";
		return Ref<ArrayMesh>();
	}
	const Ref<ArrayMesh> mesh = StudioFoliage::merge_meshes(node, r_error);
	memdelete(node);
	return mesh;
}

void StudioScene3D::fill_scatter(Node3D *p_holder, const Dictionary &p_object, const Vector<WalkSolid> &p_solids, real_t p_floor) {
	const Dictionary settings = StudioFoliage::scatter_settings(p_object);
	const String source = settings["source"];
	const String id = p_object.get("id", "");
	Ref<Mesh> mesh;
	Ref<Material> material;
	if (source == "prop") {
		String error;
		mesh = scatter_prop_mesh(settings["prop_id"], error);
		if (mesh.is_null()) {
			WARN_PRINT(vformat("Scatter \"%s\": prop \"%s\" is empty here, %s.", id, String(settings["prop_id"]), error));
			return;
		}
	} else {
		mesh = StudioFoliage::builtin_mesh(source);
		material = scatter_material(p_object, mesh->get_aabb());
	}
	const int count = settings["count"];
	if (count > StudioFoliage::WARN_COUNT) {
		WARN_PRINT(vformat("Scatter \"%s\" asks for %d instances; above %d is heavy for a mid-range GPU.", id, count, StudioFoliage::WARN_COUNT));
	}
	if (bool(settings["cast_shadow"]) && count > StudioFoliage::WARN_SHADOW_COUNT) {
		WARN_PRINT(vformat("Scatter \"%s\" casts shadows from more than %d instances.", id, StudioFoliage::WARN_SHADOW_COUNT));
	}
	const StudioFoliage::Instances data = StudioFoliage::generate(p_object, item_transform(p_object), p_solids, p_floor);
	p_holder->add_child(StudioFoliage::make_instance(p_object, mesh, data, source != "prop", material));
}

Dictionary StudioScene3D::find_marker(const Dictionary &p_scene, const String &p_marker_id) {
	const Variant camera = p_scene.get("camera", Variant());
	if (p_marker_id.is_empty() || camera.get_type() != Variant::DICTIONARY) {
		return Dictionary();
	}
	const Variant list = Dictionary(camera).get("markers", Variant());
	if (list.get_type() != Variant::ARRAY) {
		return Dictionary();
	}
	const Array markers = list;
	for (int i = 0; i < markers.size(); i++) {
		if (markers[i].get_type() == Variant::DICTIONARY && String(Dictionary(markers[i]).get("id", "")) == p_marker_id) {
			return markers[i];
		}
	}
	return Dictionary();
}

Node3D *StudioScene3D::find_object_node(Node3D *p_root, const String &p_object_id) {
	if (!p_root || p_object_id.is_empty()) {
		return nullptr;
	}
	for (int i = 0; i < p_root->get_child_count(); i++) {
		Node3D *child = Object::cast_to<Node3D>(p_root->get_child(i));
		if (child && String(child->get_meta(SNAME("studio_object_id"), String())) == p_object_id) {
			return child;
		}
	}
	return nullptr;
}

Node3D *StudioScene3D::editable_object_node(Node3D *p_root, const Dictionary &p_object) {
	Node3D *holder = find_object_node(p_root, String(p_object.get("id", "")));
	if (!holder || !holder->has_meta(SNAME("studio_batch_node"))) {
		return holder;
	}
	MultiMeshInstance3D *batch = Object::cast_to<MultiMeshInstance3D>(holder->get_meta(SNAME("studio_batch_node")).get_validated_object());
	const int index = holder->get_meta(SNAME("studio_batch_index"), -1);
	holder->remove_meta(SNAME("studio_batch_node"));
	holder->remove_meta(SNAME("studio_batch_index"));
	if (batch) {
		const Ref<MultiMesh> multimesh = batch->get_multimesh();
		if (multimesh.is_valid() && index >= 0 && index < multimesh->get_instance_count()) {
			multimesh->set_instance_transform(index, Transform3D(Basis().scaled(Vector3()), Vector3())); // Hidden.
		}
	}
	holder->add_child(StudioTiles::make_tile(p_object));
	return holder;
}

StudioScene3D::PropTimes *StudioScene3D::prop_times = nullptr;

// For the timing line: distinct props, the extra instances of them, and how many instances are models.
static String _prop_repeats(const Array &p_objects) {
	HashMap<String, bool> seen; // Prop key -> is a model.
	int instances = 0;
	int models = 0;
	for (int i = 0; i < p_objects.size(); i++) {
		const Dictionary object = p_objects[i];
		if (String(object.get("kind", "")) != "prop_3d") {
			continue;
		}
		const String key = StudioScene3D::has_inline_prop(object) ? "inline:" + itos(object["prop"].hash()) : String(object.get("prop_id", ""));
		if (!seen.has(key)) {
			const Dictionary prop = StudioScene3D::object_prop(object); // Empty for a bare .glb or a missing prop.
			const bool glb = prop.is_empty() && StudioPropBuilder::resolve_prop_id(String(object.get("prop_id", ""))).get_extension().to_lower() == "glb";
			seen[key] = glb || (!prop.is_empty() && StudioPropBuilder::is_model_prop(prop));
		}
		instances++;
		models += seen[key] ? 1 : 0;
	}
	return vformat("unique=%d repeats=%d model=%d", seen.size(), instances - seen.size(), models);
}

Node3D *StudioScene3D::build_object_node(const Dictionary &p_normalized_scene, int p_index) {
	const Array objects = p_normalized_scene["objects"];
	Node3D *holder = _build_object(objects[p_index], true, p_normalized_scene);
	holder->set_meta(SNAME("studio_drag_key"), "object:" + itos(p_index));
	return holder;
}

Node3D *StudioScene3D::build(const Dictionary &p_scene_in, const BuildOptions &p_options) {
	const auto mark = [&](const char *p_stage) {
		if (p_options.timing) {
			p_options.timing->mark(p_stage);
		}
	};
	const Dictionary scene = normalize(p_scene_in);
	mark("normalize");
	Node3D *root = memnew(Node3D);
	root->set_name("Scene");

	WorldEnvironment *world_environment = memnew(WorldEnvironment);
	world_environment->set_name("WorldEnvironment");
	world_environment->set_environment(make_environment(scene));
	root->add_child(world_environment);
	mark("env");

	const Dictionary camera_data = scene["camera"];
	if (!p_options.editor) {
		Camera3D *camera = memnew(Camera3D);
		camera->set_name("SceneCamera");
		camera->set_transform(item_transform(camera_data));
		camera->set_fov(double(camera_data.get("fov", 30.0)));
		root->add_child(camera);
	}

	const Array lights = scene["lights"];
	for (int i = 0; i < lights.size(); i++) {
		const Dictionary data = lights[i];
		const String type = String(data["type"]);
		Light3D *light = nullptr;
		if (type == "directional") {
			light = memnew(DirectionalLight3D);
		} else if (type == "spot") {
			light = memnew(SpotLight3D);
			light->set_param(Light3D::PARAM_RANGE, double(data["range"]));
			light->set_param(Light3D::PARAM_SPOT_ANGLE, double(data["spot_angle"]));
		} else {
			light = memnew(OmniLight3D);
			light->set_param(Light3D::PARAM_RANGE, double(data["range"]));
		}
		const String light_name = String(data["name"]);
		light->set_name(light_name.is_empty() ? type : light_name);
		light->set_meta(SNAME("studio_light_id"), String(data.get("id", "")));
		light->set_meta(SNAME("studio_drag_key"), "light:" + itos(i)); // The editor moves these alone while dragging.
		light->set_transform(item_transform(data));
		light->set_color(Color::html(String(data["color"])));
		light->set_param(Light3D::PARAM_ENERGY, double(data["energy"]));
		light->set_shadow(bool(data["shadow_enabled"]));
		light->set_param(Light3D::PARAM_SHADOW_BLUR, CLAMP(double(data.get("shadow_blur", 1.0)), 0.0, 10.0));
		// Bias: only when the file sets it, so each light type keeps the engine's default.
		if (_is_numeric(data.get("shadow_bias", Variant()))) {
			light->set_param(Light3D::PARAM_SHADOW_BIAS, _setting(data, "shadow_bias", 0.1, 0.0, 10.0));
		}
		if (_is_numeric(data.get("shadow_normal_bias", Variant()))) {
			light->set_param(Light3D::PARAM_SHADOW_NORMAL_BIAS, _setting(data, "shadow_normal_bias", 1.0, 0.0, 10.0));
		}
		if (type != "directional") {
			const double opacity = CLAMP(double(data.get("ray_opacity", 0.25)), 0.0, 1.0);
			light->set_meta("studio_ray_opacity", opacity);
			if (data.get("god_ray", false).booleanize()) {
				StudioGodRays::set_ray(light, true, opacity); // Also turns shadows on.
			}
		}
		root->add_child(light);

		if (p_options.editor) {
			const Color icon = Color::html(String(data["color"]));
			Ref<ImmediateMesh> lines;
			lines.instantiate();
			lines->surface_begin(Mesh::PRIMITIVE_LINES);
			_line_box(lines, AABB(Vector3(-0.12, -0.12, -0.12), Vector3(0.24, 0.24, 0.24)), icon);
			if (type != "omni") {
				_line(lines, Vector3(), Vector3(0, 0, -1.2), icon); // Pointing direction (-Z).
			}
			lines->surface_end();
			Node3D *helper = _make_lines(item_transform(data), lines);
			helper->set_meta(SNAME("studio_drag_key"), "light:" + itos(i));
			root->add_child(helper);
		}
	}

	mark("lights");

	const real_t floor_height = double(scene.get("floor_height", 0.0));
	const Vector<Rect2> holes = StudioTerrain::floor_holes(scene);
	if (MeshInstance3D *ground = StudioTiles::make_ground(scene.get("floor_texture", Dictionary()), floor_height)) {
		StudioTerrain::cut_ground_holes(ground, holes);
		root->add_child(ground);
	}
	mark("ground");

	const Array objects = scene["objects"];
	// Identical, fully opaque tiles share one MultiMesh (one draw call) instead of a mesh each.
	HashMap<String, Vector<int>> tile_groups; // batch_key -> object indices, in scene order.
	for (int i = 0; i < objects.size(); i++) {
		const Dictionary object = objects[i];
		if (String(object.get("kind", "")) == "tile_3d" && StudioPropBuilder::read_opacity(object) >= real_t(1.0)) {
			tile_groups[StudioTiles::batch_key(object)].push_back(i);
		}
	}
	HashSet<int> batched;
	for (const KeyValue<String, Vector<int>> &group : tile_groups) {
		if (group.value.size() >= 2) {
			for (const int index : group.value) {
				batched.insert(index);
			}
		}
	}
	// Moving props in a simulated scene: a floor at floor_height, and bodies for the solid props they land on.
	const bool static_bodies = p_options.physics == StudioPropBuilder::PHYSICS_ACTIVE && has_moving_props(scene);
	if (static_bodies) {
		root->add_child(holes.is_empty() ? StudioPropBuilder::make_physics_floor(floor_height) : StudioTerrain::make_holed_physics_floor(floor_height, holes));
	}
	mark("tiles");
	uint64_t terrain_usec = 0;
	Vector<Node3D *> holders;
	PropTimes times;
	prop_times = p_options.timing ? &times : nullptr;
	String slowest_id;
	uint64_t slowest_usec = 0;
	int over_5ms = 0;
	for (int i = 0; i < objects.size(); i++) {
		const uint64_t object_start = p_options.timing ? StudioEditTiming::now() : 0;
		const bool time_terrain = p_options.timing && String(Dictionary(objects[i]).get("kind", "")) == "terrain_3d";
		const uint64_t terrain_start = time_terrain ? StudioEditTiming::now() : 0;
		Node3D *holder = _build_object(objects[i], p_options.editor, scene, batched.has(i), p_options.physics, static_bodies);
		holder->set_meta(SNAME("studio_drag_key"), "object:" + itos(i));
		holders.push_back(holder);
		root->add_child(holder);
		if (time_terrain) {
			terrain_usec += StudioEditTiming::now() - terrain_start;
		}
		if (p_options.timing) {
			const uint64_t took = StudioEditTiming::now() - object_start;
			if (took > slowest_usec) {
				slowest_usec = took;
				slowest_id = String(Dictionary(objects[i]).get("id", ""));
			}
			over_5ms += took > 5000 ? 1 : 0;
		}
	}
	prop_times = nullptr;
	if (p_options.timing) {
		p_options.timing->mark("objects", terrain_usec);
		p_options.timing->add("terrain", terrain_usec);
		p_options.timing->objects = objects.size();
		print_line(vformat("[shika-timing] props: lookup=%.1f normalize=%.1f parts=%.1f instantiate=%.1f tint=%.1f | slowest=%s %.1fms over5ms=%d %s", times.lookup / 1000.0, times.normalize / 1000.0, times.parts / 1000.0, times.instantiate / 1000.0, times.tint / 1000.0, slowest_id, slowest_usec / 1000.0, over_5ms, _prop_repeats(objects)));
	}
	int batch_count = 0;
	for (const KeyValue<String, Vector<int>> &group : tile_groups) {
		if (group.value.size() < 2) {
			continue;
		}
		Ref<Mesh> mesh;
		Ref<StandardMaterial3D> material;
		StudioTiles::build_tile(objects[group.value[0]], mesh, material);
		Ref<MultiMesh> multimesh;
		multimesh.instantiate();
		multimesh->set_transform_format(MultiMesh::TRANSFORM_3D);
		multimesh->set_mesh(mesh);
		multimesh->set_instance_count(group.value.size());
		MultiMeshInstance3D *instance = memnew(MultiMeshInstance3D);
		instance->set_name(vformat("TileBatch%d", batch_count++));
		instance->set_meta(SNAME("studio_tile_batch"), true);
		for (int k = 0; k < group.value.size(); k++) {
			multimesh->set_instance_transform(k, object_transform(objects[group.value[k]]));
			holders[group.value[k]]->set_meta(SNAME("studio_batch_node"), instance);
			holders[group.value[k]]->set_meta(SNAME("studio_batch_index"), k);
		}
		instance->set_multimesh(multimesh);
		instance->set_material_override(material);
		root->add_child(instance);
	}

	mark("batches");

	Vector<WalkSolid> solids;
	collect_walk_solids(scene, solids);
	if (p_options.timing) {
		p_options.timing->solids = solids.size();
	}
	mark("walk_solids");
	for (int i = 0; i < objects.size(); i++) {
		if (String(Dictionary(objects[i]).get("kind", "")) == "scatter_3d") {
			fill_scatter(holders[i], objects[i], solids, floor_height);
		}
	}
	mark("scatter");
	StudioFoliage::apply_wind(root, StudioFoliage::effective_wind(scene["environment"]));
	mark("wind");
	if (has_character_shadows(scene)) {
		for (int i = 0; i < objects.size(); i++) {
			place_character_shadow(holders[i], solids, floor_height);
		}
	}
	mark("shadows");

	// God rays stop at solid geometry; this covers scene lights and the lights of placed props.
	Vector<MeshInstance3D *> rays;
	StudioGodRays::collect(root, rays);
	if (!rays.is_empty()) {
		StudioGodRays::apply_occlusion(root, solids, true, floor_height);
	}
	mark("god_rays");

	if (p_options.editor) {
		const Array markers = camera_data["markers"];
		for (int i = 0; i < markers.size(); i++) {
			const Dictionary marker = markers[i];
			Ref<ImmediateMesh> lines;
			lines.instantiate();
			lines->surface_begin(Mesh::PRIMITIVE_LINES);
			_camera_lines(lines, double(marker.get("fov", 30.0)), Color(1.0, 0.8, 0.2), 1.2, 0.25);
			lines->surface_end();
			Node3D *helper = _make_lines(item_transform(marker), lines);
			helper->set_meta(SNAME("studio_drag_key"), "marker:" + itos(i));
			root->add_child(helper);
		}
		if (p_options.show_camera) {
			Ref<ImmediateMesh> lines;
			lines.instantiate();
			lines->surface_begin(Mesh::PRIMITIVE_LINES);
			_camera_lines(lines, double(camera_data.get("fov", 30.0)), Color(0.3, 0.9, 1.0), 3.0, 0.4);
			lines->surface_end();
			Node3D *helper = _make_lines(item_transform(camera_data), lines);
			helper->set_meta(SNAME("studio_drag_key"), "camera");
			root->add_child(helper);
		}
	}
	mark("helpers");
	return root;
}
