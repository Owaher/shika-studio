/**************************************************************************/
/*  studio_ai_schema.cpp                                                  */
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

// Schemas are generated from the definitions the Studio itself uses: the default_*() functions give the
// fields, types and defaults; StudioScene3D::get_number_ranges() the limits normalize() applies; the Event
// Manager's table the event commands. Only what none of those can say (enums, units, renderer needs) is
// listed here.

#include "studio_ai.h"

#include "studio_events_page.h"
#include "studio_foliage.h"
#include "studio_interchange.h"
#include "studio_material_presets.h"
#include "studio_prop_builder.h"
#include "studio_prop_shapes.h"
#include "studio_scene3d_builder.h"
#include "studio_weather_3d.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/os/os.h"

namespace {

const char *OBJECT_KINDS[] = { "prop_3d", "tile_3d", "sprite_2d", "npc", "player_spawn", "trigger_3d", "crowd_zone_3d", "reflection_probe", "decal_3d", "scatter_3d", "terrain_3d" };
const char *LIGHT_TYPES[] = { "directional", "omni", "spot" };
const char *SCHEMA_NAMES[] = { "engine_capabilities", "scene", "map", "prop", "material", "environment", "event_commands", "event_render" };

struct Extra {
	const char *path;
	const char *choices; // "a|b|c" or "".
	const char *unit;
	const char *depends_on; // A field that must be on, or "".
	const char *renderer; // "" for every renderer.
};

const Extra EXTRAS[] = {
	{ "movement", "side|free", "", "", "" },
	{ "sprite_sheet", "auto|side|rpg", "", "", "" },
	{ "walk_speed", "", "m/s", "", "" },
	{ "floor_height", "", "m", "", "" },
	{ "environment.tonemap_mode", "linear|filmic|aces|agx", "", "", "" },
	{ "environment.fog.mode", "exponential|linear", "", "environment.fog.enabled", "" },
	{ "environment.fog.start", "", "m", "environment.fog.enabled", "" },
	{ "environment.fog.end", "", "m", "environment.fog.enabled", "" },
	{ "environment.ssao.radius", "", "m", "environment.ssao.enabled", "forward_plus" },
	{ "environment.ssao.intensity", "", "", "environment.ssao.enabled", "forward_plus" },
	{ "environment.ssil.radius", "", "m", "environment.ssil.enabled", "forward_plus" },
	{ "environment.ssil.intensity", "", "", "environment.ssil.enabled", "forward_plus" },
	{ "environment.sky_radiance", "", "", "environment.sky.enabled", "" },
	{ "environment.ambient_source", "background|disabled|color|sky", "", "", "" },
	{ "environment.reflected_light_source", "background|disabled|sky", "", "", "" },
	{ "environment.fog.height", "", "m", "environment.fog.enabled", "" },
	{ "environment.ssr.max_steps", "", "", "environment.ssr.enabled", "forward_plus" },
	{ "environment.sdfgi.min_cell_size", "", "m", "environment.sdfgi.enabled", "forward_plus" },
	{ "environment.volumetric_fog.density", "", "", "environment.volumetric_fog.enabled", "forward_plus" },
	{ "environment.volumetric_fog.length", "", "m", "environment.volumetric_fog.enabled", "forward_plus" },
	{ "camera.dof.near.distance", "", "m", "camera.dof.near.enabled", "forward_plus" },
	{ "camera.dof.far.distance", "", "m", "camera.dof.far.enabled", "forward_plus" },
	{ "update_mode", "once|always", "", "", "" },
	{ "camera.fov", "", "deg", "", "" },
	{ "position", "", "m", "", "" },
	{ "rotation_deg", "", "deg", "", "" },
	{ "trigger_type", "event|exit", "", "", "" },
	{ "activation", "touch|action", "", "", "" },
	{ "behavior", "pass_through|stroll_pause", "", "", "" },
	{ "orientation", "floor|wall", "", "", "" },
	{ "facing", "down|up|left|right", "", "", "" },
	{ "pivot_preset", "bottom_center|center|back_center", "", "", "" },
	{ "physics_mode", "static|dynamic|pushable", "", "", "" },
	{ "transparency", "auto|opaque|alpha|scissor|hash", "", "", "" },
	{ "cull_mode", "auto|back|front|disabled", "", "", "" },
	{ "material.transparency", "auto|opaque|alpha|scissor|hash", "", "", "" },
	{ "material.cull_mode", "auto|back|front|disabled", "", "", "" },
};

const Extra *_extra(const String &p_path) {
	for (const Extra &extra : EXTRAS) {
		if (p_path == extra.path) {
			return &extra;
		}
	}
	return nullptr;
}

String _type_name(const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::BOOL:
			return "boolean";
		case Variant::INT:
			return "integer";
		case Variant::FLOAT:
			return "number";
		case Variant::STRING:
			return String(p_value).begins_with("#") ? "color" : "string";
		case Variant::ARRAY:
			return "array";
		case Variant::DICTIONARY:
			return "object";
		default:
			return "any";
	}
}

// One field per leaf of p_defaults, keyed "a.b.c". p_prefix is the key prefix, p_match the path the
// range and extra tables are keyed by (the same, except for object and light fields).
void _add_fields(Dictionary &r_fields, const Dictionary &p_defaults, const String &p_prefix, const String &p_match, const String &p_scope) {
	int range_count = 0;
	const StudioScene3D::NumberRange *ranges = StudioScene3D::get_number_ranges(range_count);
	const Array keys = p_defaults.keys();
	for (const Variant &key_value : keys) {
		const String key = key_value;
		const Variant value = p_defaults[key_value];
		const String path = p_prefix + key;
		const String match = p_match + key;
		if (value.get_type() == Variant::DICTIONARY) {
			_add_fields(r_fields, value, path + ".", match + ".", p_scope);
			continue;
		}
		Dictionary field;
		field["type"] = _type_name(value);
		field["default"] = value;
		field["required"] = false; // normalize() fills every missing key.
		field["scope"] = p_scope;
		for (int i = 0; i < range_count; i++) {
			if (match == ranges[i].path) {
				field["type"] = "number";
				field["min"] = ranges[i].min;
				field["max"] = ranges[i].max;
			}
		}
		if (const Extra *extra = _extra(match)) {
			if (extra->choices[0]) {
				field["enum"] = String(extra->choices).split("|");
			}
			if (extra->unit[0]) {
				field["unit"] = extra->unit;
			}
			if (extra->depends_on[0]) {
				Array depends;
				depends.push_back(extra->depends_on);
				field["depends_on"] = depends;
			}
			if (extra->renderer[0]) {
				Array renderers;
				renderers.push_back(extra->renderer);
				field["renderer"] = renderers;
			}
		}
		r_fields[path] = field;
	}
}

// The keys normalize() never adds: optional environment settings, the fog extras and camera.dof.
void _add_optional_fields(Dictionary &r_fields, bool p_camera) {
	Dictionary optional;
	Dictionary environment = StudioScene3D::optional_environment();
	environment["wind"] = StudioFoliage::effective_wind(Variant());
	optional["environment"] = environment;
	if (p_camera) {
		Dictionary camera;
		camera["dof"] = StudioScene3D::default_dof();
		optional["camera"] = camera;
	}
	Dictionary added;
	_add_fields(added, optional, String(), String(), "runtime");
	for (const Variant &key : added.keys()) {
		Dictionary field = added[key];
		field["optional"] = true; // Omitted means off (or the engine's default).
		if (String(key) == "environment.fog.depth_curve") {
			field["note"] = "Linear (depth) fog mode only; exponential fog ignores it.";
		}
		r_fields[key] = field;
	}
}

// The link keys normalize() stores only when set, and the preset file format.
Dictionary _preset_link_fields() {
	Dictionary links;
	links["preset"] = "A material preset ID. The part's flat keys stay a snapshot, used when the preset is missing.";
	links["preset_overrides"] = "Keys where the part's own value wins over its preset: " + String(", ").join(StudioMaterialPresets::get_keys()) + ".";
	links["face_presets"] = "box / wedge: {face: preset ID}. face_textures > face_presets > preset (+ preset_overrides) > snapshot.";
	links["preset_file"] = "res://data/materials/<id>.json: {schema_version: 1, id, name, material: {any of the preset keys}}. A built-in's ID is merged over the built-in.";
	PackedStringArray builtins;
	for (const Variant &value : StudioMaterialPresets::list()) {
		const Dictionary preset = value;
		if (bool(preset["builtin"])) {
			builtins.push_back(preset["id"]);
		}
	}
	links["builtin_presets"] = builtins;
	return links;
}

void _set_range(Dictionary &r_fields, const String &p_path, double p_min, double p_max) {
	if (!r_fields.has(p_path)) {
		return;
	}
	Dictionary field = r_fields[p_path];
	field["min"] = p_min;
	field["max"] = p_max;
}

// The optional 3D sprite keys (also the "sprite3d" block of a characters.json record, where the object's own
// key wins). None is added by normalize().
void _add_sprite_fields(Dictionary &r_fields) {
	const Dictionary defaults = StudioScene3D::sprite_settings(Dictionary());
	for (const Variant &key : defaults.keys()) {
		const String name = key;
		const Variant value = defaults[key];
		Dictionary field;
		field["type"] = _type_name(value);
		field["default"] = value;
		field["required"] = false;
		field["optional"] = true;
		field["scope"] = "runtime";
		r_fields[name] = field;
	}
	const auto choices = [&](const char *p_name, const char *p_values) {
		Dictionary field = r_fields[p_name];
		field["enum"] = String(p_values).split("|");
	};
	const auto note = [&](const char *p_name, const char *p_text) {
		Dictionary field = r_fields[p_name];
		field["note"] = p_text;
	};
	choices("alpha_cut", "discard|opaque_prepass|disabled");
	choices("billboard_pivot", "center|feet");
	choices("highlight", "none|hover|interact|always");
	_set_range(r_fields, "alpha_threshold", 0.0, 1.0);
	_set_range(r_fields, "render_priority", -128.0, 127.0);
	_set_range(r_fields, "sorting_offset", -1000.0, 1000.0);
	_set_range(r_fields, "ground_offset_px", -512.0, 512.0);
	note("ground_offset_px", "Texture pixels the art moves down: positive sinks it (closes transparent padding under the feet), negative raises it.");
	note("billboard_pivot", "feet: an \"enabled\" billboard turns about its feet instead of its centre.");
	note("highlight", "Outline: hover (pointer over an npc), interact (player within its interact_radius), always (any sprite).");
	note("mipmaps", "Nearest with mipmaps; the texture's import needs Mipmaps > Generate.");
	note("render_priority", "Only orders see-through sprites (alpha_cut disabled or opacity below 1).");
	note("sorting_offset", "Only orders see-through sprites.");
}

Dictionary _schema(const String &p_name, const Dictionary &p_fields) {
	Dictionary schema;
	schema["ok"] = true;
	schema["schema_version"] = StudioAI::SCHEMA_VERSION;
	schema["name"] = p_name;
	schema["fields"] = p_fields;
	return schema;
}

// The ranges normalize() applies to a material, read by running values far outside them through it.
void _add_material_ranges(Dictionary &r_fields, const String &p_prefix) {
	for (const String &key : String("roughness,metallic,alpha,normal_scale,ao_light_affect,alpha_scissor_threshold,triplanar_sharpness").split(",")) {
		double limits[2];
		for (int side = 0; side < 2; side++) {
			Dictionary material;
			material[key] = side == 0 ? -1e9 : 1e9;
			Dictionary part = StudioPropBuilder::default_part("box", "Box");
			part["material"] = material;
			Array parts;
			parts.push_back(part);
			Dictionary prop;
			prop["parts"] = parts;
			const Array normalized = StudioPropBuilder::normalize(prop)["parts"];
			limits[side] = Dictionary(Dictionary(normalized[0])["material"])[key];
		}
		_set_range(r_fields, p_prefix + key, limits[0], limits[1]);
	}
}

// A material's "foliage" block: stored only when set.
void _add_foliage_fields(Dictionary &r_fields, const String &p_prefix) {
	Dictionary wrapper;
	wrapper["foliage"] = StudioFoliage::default_block();
	Dictionary added;
	_add_fields(added, wrapper, String(), String(), "runtime");
	for (const Variant &key : added.keys()) {
		Dictionary field = added[key];
		field["optional"] = true; // Omitted: the StandardMaterial3D as before.
		r_fields[p_prefix + String(key)] = field;
	}
	Dictionary mode = r_fields[p_prefix + "foliage.mode"];
	mode["enum"] = StudioFoliage::get_modes();
	_set_range(r_fields, p_prefix + "foliage.sway_strength", 0.0, 2.0);
	_set_range(r_fields, p_prefix + "foliage.sway_speed", 0.0, 10.0);
	_set_range(r_fields, p_prefix + "foliage.sway_frequency", 0.0, 10.0);
	_set_range(r_fields, p_prefix + "foliage.gust_strength", 0.0, 2.0);
	_set_range(r_fields, p_prefix + "foliage.backlight_strength", 0.0, 4.0);
	_set_range(r_fields, p_prefix + "foliage.alpha_scissor_threshold", 0.0, 1.0);
}

void _add_scatter_fields(Dictionary &r_fields) {
	const char *choices[][2] = { { "region_shape", "rect|circle" }, { "source", "grass_clump|shrub_cluster|vine_drape|prop" } };
	for (const auto &choice : choices) {
		Dictionary field = r_fields[choice[0]];
		field["enum"] = String(choice[1]).split("|");
	}
	_set_range(r_fields, "seed", 0, 2147483647);
	_set_range(r_fields, "count", 1, StudioFoliage::MAX_COUNT);
	_set_range(r_fields, "scale_range", 0.01, 20.0);
	_set_range(r_fields, "yaw_range_deg", -360.0, 360.0);
	_set_range(r_fields, "tilt_max_deg", 0.0, 90.0);
	_set_range(r_fields, "min_spacing", 0.0, 10.0);
	_set_range(r_fields, "max_slope_deg", 0.0, 90.0);
	_set_range(r_fields, "visibility_range_end", 0.0, 4096.0);
	_set_range(r_fields, "visibility_range_fade_margin", 0.0, 512.0);
	_add_foliage_fields(r_fields, "material.");
}

// Light shadow bias: written only when set, so each light type keeps the engine's default.
void _add_bias_fields(Dictionary &r_fields) {
	for (const char *key : { "shadow_bias", "shadow_normal_bias" }) {
		Dictionary field;
		field["type"] = "number";
		field["min"] = 0.0;
		field["max"] = 10.0;
		field["required"] = false;
		field["optional"] = true;
		field["scope"] = "runtime";
		r_fields[key] = field;
	}
}

// Written on save only when the file uses a listed feature.
void _add_requires_field(Dictionary &r_fields) {
	Dictionary field;
	field["type"] = "array";
	field["items"] = StudioInterchange::get_known_features();
	field["required"] = false;
	field["optional"] = true;
	field["scope"] = "editor";
	field["description"] = "Features this file uses, sorted. Set by the Studio on save and left out when there are none; unknown names are kept.";
	r_fields["studio_requires"] = field;
}

Dictionary _area_schema(const String &p_name, const Dictionary &p_defaults) {
	Dictionary top = p_defaults.duplicate(true);
	top.erase("lights");
	top.erase("objects");
	Dictionary fields;
	_add_fields(fields, top, String(), String(), "runtime");
	_add_optional_fields(fields, true);
	_add_requires_field(fields);
	Dictionary schema = _schema(p_name, fields);

	Dictionary weather = fields["weather_preset"];
	weather["enum"] = StudioWeather3D::get_presets();

	// Phase 6A: read when present; loading never adds them.
	const auto walk_key = [](Dictionary &r_target, const char *p_key, const char *p_type, const char *p_note) {
		Dictionary field;
		field["type"] = p_type;
		field["required"] = false;
		field["optional"] = true;
		field["scope"] = "runtime";
		field["note"] = p_note;
		r_target[p_key] = field;
	};
	walk_key(fields, "ground_snap", "boolean", "NPCs, scripted moves and crowd passersby follow surfaces (steps of 0.45 m, slopes of 50 degrees). Omitted: false. New maps set true.");
	walk_key(fields, "walk_slide", "boolean", "Free movement slides along angled walls. Omitted: false. New maps set true.");
	walk_key(fields, "camera_bounds", "object", "{\"min\": [x, z], \"max\": [x, z]}: the point the camera follows the player at is held inside. Corners may be in any order; an axis with no width holds the camera there.");

	Dictionary objects;
	for (const char *kind : OBJECT_KINDS) {
		Dictionary object_fields;
		_add_fields(object_fields, StudioScene3D::default_object(kind), String(), String(), "runtime");
		if (String(kind) == "reflection_probe") {
			_set_range(object_fields, "intensity", 0.0, 1.0);
			_set_range(object_fields, "max_distance", 0.0, 16384.0);
		}
		if (String(kind) == "decal_3d") {
			_set_range(object_fields, "emission_energy", 0.0, 16.0);
			_set_range(object_fields, "albedo_mix", 0.0, 1.0);
			_set_range(object_fields, "normal_fade", 0.0, 0.999);
			_set_range(object_fields, "upper_fade", 0.0, 8.0);
			_set_range(object_fields, "lower_fade", 0.0, 8.0);
			_set_range(object_fields, "distance_fade.begin", 0.0, 4096.0);
			_set_range(object_fields, "distance_fade.length", 0.0, 4096.0);
			_set_range(object_fields, "cull_mask", 0.0, 1048575.0);
			Dictionary affect;
			affect["type"] = "boolean";
			affect["default"] = false;
			affect["required"] = false;
			affect["optional"] = true;
			affect["scope"] = "runtime";
			affect["note"] = "Off: render layer 20 (cutouts, characters, blob shadows, balloons) is removed from cull_mask at build time; the saved cull_mask is not rewritten.";
			object_fields["affect_sprites"] = affect;
		}
		if (String(kind) == "sprite_2d" || String(kind) == "npc" || String(kind) == "player_spawn") {
			_add_sprite_fields(object_fields);
		}
		if (String(kind) == "scatter_3d") {
			_add_scatter_fields(object_fields);
		}
		if (String(kind) == "terrain_3d") {
			_set_range(object_fields, "uv_scale", 0.001, 1000.0);
			Dictionary heights = object_fields["heights"];
			heights["default"] = Array(); // 1089 zeros otherwise.
			heights["note"] = "(cells X + 1) * (cells Z + 1) metres above position.y, rounded to 0.001, row by row along +Z: heights[j * (cells X + 1) + i]. Each cell splits along (i, j) to (i+1, j+1). -500 to 500.";
			Dictionary cells = object_fields["cells"];
			cells["note"] = "[X, Z] cells, 1-128 each.";
			Dictionary size = object_fields["size"];
			size["note"] = "[X, Z] metres, 1-1000, each cell at least 0.25 m. The patch is centred on position and never rotated or scaled.";
		}
		if (String(kind) == "npc" || String(kind) == "crowd_zone_3d") {
			walk_key(object_fields, "ground_snap", "boolean", "Overrides the area's ground_snap.");
		}
		if (String(kind) == "player_spawn" || String(kind) == "trigger_3d") {
			const char *key = String(kind) == "player_spawn" ? "facing" : "arrival_facing";
			walk_key(object_fields, key, "string", String(kind) == "player_spawn" ? "The player's starting direction. Omitted: unchanged." : "An exit with a door_id: the player's direction on arriving through it. Omitted: unchanged.");
			Dictionary facing = object_fields[key];
			facing["enum"] = String("down|up|left|right").split("|");
		}
		objects[kind] = object_fields;
	}
	schema["objects"] = objects;

	Dictionary lights;
	for (const char *type : LIGHT_TYPES) {
		Dictionary light_fields;
		_add_fields(light_fields, StudioScene3D::default_light(type), String(), String(), "runtime");
		_set_range(light_fields, "shadow_blur", 0.0, 10.0);
		_set_range(light_fields, "ray_opacity", 0.0, 1.0);
		_add_bias_fields(light_fields);
		lights[type] = light_fields;
	}
	schema["lights"] = lights;

	Dictionary marker_fields;
	_add_fields(marker_fields, StudioScene3D::default_marker("marker", Transform3D(), 30.0), String(), String(), "runtime");
	_set_range(marker_fields, "fov", 1.0, 179.0);
	schema["camera_marker"] = marker_fields;

	Dictionary optional;
	optional["folder_id"] = "Editor grouping (scope: editor).";
	optional["editor_locked"] = "Locks selection in the editor (scope: editor).";
	optional["condition_switch"] = "npc / trigger_3d: present only while this switch is on.";
	optional["prop"] = "prop_3d: an inline prop used instead of prop_id.";
	optional["physics_mode"] = "prop_3d: overrides the prop's physics (also mass, friction, bounce, gravity_scale, push_impulse).";
	optional["media_type"] = "sprite_2d sheet animation: also media_hframes, media_vframes, media_frames, media_fps, media_loop.";
	schema["optional_object_fields"] = optional;

	Dictionary example = p_defaults.duplicate(true);
	example["id"] = String("example_") + p_name;
	Array objects_example;
	Dictionary spawn = StudioScene3D::default_object("player_spawn");
	spawn["id"] = "player";
	objects_example.push_back(spawn);
	example["objects"] = objects_example;
	Array examples;
	examples.push_back(example);
	schema["examples"] = examples;
	return schema;
}

Dictionary _prop_schema() {
	Dictionary empty;
	empty["parts"] = Array();
	Dictionary top = StudioPropBuilder::normalize(empty);
	top.erase("parts");
	Dictionary fields;
	_add_fields(fields, top, String(), String(), "runtime");
	_set_range(fields, "opacity", 0.0, 1.0);
	_add_requires_field(fields);
	Dictionary schema = _schema("prop", fields);

	Dictionary parts;
	for (const String &shape : StudioPropBuilder::get_shapes()) {
		Dictionary part_fields;
		_add_fields(part_fields, StudioPropBuilder::default_part(shape, shape.capitalize()), String(), String(), "runtime");
		_set_range(part_fields, "opacity", 0.0, 1.0);
		_add_material_ranges(part_fields, "material.");
		_add_foliage_fields(part_fields, "material.");
		// Optional: stored only when a value differs from its default.
		int spec_count = 0;
		const StudioPropShapes::Spec *specs = StudioPropShapes::get_specs(shape, spec_count);
		const Dictionary spec_defaults = StudioPropShapes::params(shape, Variant());
		for (int i = 0; i < spec_count; i++) {
			Dictionary field;
			const StudioPropShapes::ParamType type = specs[i].type;
			field["type"] = type == StudioPropShapes::PARAM_BOOL ? "boolean" : (type == StudioPropShapes::PARAM_ENUM ? "string" : (type == StudioPropShapes::PARAM_INT ? "integer" : "number"));
			field["default"] = spec_defaults[specs[i].key];
			if (type == StudioPropShapes::PARAM_ENUM) {
				field["enum"] = String(specs[i].options).split(",");
			} else if (type != StudioPropShapes::PARAM_BOOL) {
				field["min"] = specs[i].min;
				field["max"] = specs[i].max;
			}
			field["required"] = false;
			field["optional"] = true;
			field["scope"] = "runtime";
			part_fields[String("shape_params.") + specs[i].key] = field;
		}
		if (String(shape) == "path") {
			const auto array_field = [&](const char *p_key, const char *p_note) {
				Dictionary field;
				field["type"] = "array";
				field["default"] = spec_defaults[p_key];
				field["required"] = false;
				field["optional"] = true;
				field["scope"] = "runtime";
				field["note"] = p_note;
				part_fields[String("shape_params.") + p_key] = field;
			};
			array_field("points", "2 to 64 {p, in, out}: metres from the part's origin, handles relative to p; \"scale\" multiplies them.");
			array_field("profile_size", "[width, height] in metres, 0.005 to 10 (circle: width is the diameter). \"scale\" leaves it alone.");
			array_field("profile_points", "For profile \"custom\": 3 to 16 [x, y] from -0.5 to 0.5, not crossing itself.");
		}
		parts[shape] = part_fields;
	}
	schema["parts"] = parts;
	schema["material_links"] = _preset_link_fields();

	Dictionary light_fields;
	_add_fields(light_fields, StudioPropBuilder::default_light("spot", "Light"), String(), String(), "runtime");
	_set_range(light_fields, "spot_angle", 1.0, 89.0);
	_set_range(light_fields, "ray_opacity", 0.0, 1.0);
	_set_range(light_fields, "shadow_blur", 0.0, 10.0);
	_add_bias_fields(light_fields);
	schema["prop_light"] = light_fields;

	Dictionary physics_fields;
	_add_fields(physics_fields, StudioPropBuilder::physics_defaults(), String(), String(), "runtime");
	schema["physics"] = physics_fields;

	Dictionary model;
	model["model_path"] = "A .glb / .gltf under res://. A model prop has parts: [].";
	model["node_path"] = "Optional: one node inside the model (see get_asset_catalog, type glb_node).";
	model["base_scale"] = "[x, y, z]";
	model["collision_mode"] = "auto | custom (with collision_size, collision_offset).";
	model["tint"] = "#rrggbb";
	schema["model_fields"] = model;

	Dictionary example;
	example["id"] = "example_crate";
	example["name"] = "Example Crate";
	Array example_parts;
	example_parts.push_back(StudioPropBuilder::default_part("box", "Box"));
	example["parts"] = example_parts;
	Array examples;
	examples.push_back(StudioPropBuilder::normalize(example));
	schema["examples"] = examples;
	return schema;
}

Array _strings(const char *const *p_items, int p_count) {
	Array result;
	for (int i = 0; i < p_count; i++) {
		result.push_back(p_items[i]);
	}
	return result;
}

} // namespace

PackedStringArray StudioAI::get_schema_names() {
	PackedStringArray names;
	for (const char *name : SCHEMA_NAMES) {
		names.push_back(name);
	}
	return names;
}

Dictionary StudioAI::get_engine_capabilities() {
	Dictionary result;
	result["ok"] = true;
	result["schema_version"] = SCHEMA_VERSION;
	const Dictionary version = Engine::get_singleton()->get_version_info();
	result["engine_version"] = version.get("string", String());

	Dictionary renderer;
	renderer["project_method"] = GLOBAL_GET("rendering/renderer/rendering_method");
	renderer["active_method"] = OS::get_singleton()->get_current_rendering_method();
	renderer["active_driver"] = OS::get_singleton()->get_current_rendering_driver_name();
	renderer["note"] = "A headless run has no real renderer: active values then say nothing about the game.";
	result["renderer"] = renderer;

	Dictionary features;
	features["object_kinds"] = _strings(OBJECT_KINDS, int(std::size(OBJECT_KINDS)));
	features["light_types"] = _strings(LIGHT_TYPES, int(std::size(LIGHT_TYPES)));
	features["primitive_shapes"] = StudioPropBuilder::get_shapes();
	features["pivot_presets"] = StudioPropBuilder::get_pivot_presets();
	features["physics_modes"] = StudioPropBuilder::get_physics_modes();
	features["transparency_modes"] = StudioPropBuilder::get_transparency_modes();
	features["cull_modes"] = StudioPropBuilder::get_cull_modes();
	features["material_presets"] = "get_asset_catalog with type material_preset.";
	features["lighting_presets"] = "get_asset_catalog with type lighting_preset.";
	features["weather_presets"] = StudioWeather3D::get_presets();
	const Dictionary events = get_schema("event_commands");
	features["event_commands"] = Dictionary(events["commands"]).keys();
	features["model_formats"] = String("glb,gltf").split(",");
	features["studio_requires"] = StudioInterchange::get_known_features();
	result["features"] = features;

	Dictionary renderer_dependent;
	renderer_dependent["environment.ssao"] = "forward_plus";
	renderer_dependent["environment.ssil"] = "forward_plus";
	for (const char *effect : { "environment.ssr", "environment.sdfgi", "environment.volumetric_fog", "camera.dof" }) {
		renderer_dependent[effect] = "forward_plus";
	}
	result["renderer_dependent"] = renderer_dependent;

	result["tools"] = list_tools();
	result["planned_tools"] = PackedStringArray();
	result["editor_only"] = true;
	return result;
}

Dictionary StudioAI::get_schema(const String &p_name) {
	if (p_name == "engine_capabilities") {
		return get_engine_capabilities();
	}
	if (p_name == "scene") {
		return _area_schema(p_name, StudioScene3D::default_scene("example", "Example"));
	}
	if (p_name == "map") {
		return _area_schema(p_name, StudioScene3D::default_map("example", "Example"));
	}
	if (p_name == "prop") {
		return _prop_schema();
	}
	if (p_name == "material") {
		Dictionary fields;
		_add_fields(fields, StudioPropBuilder::default_material(), String(), String(), "runtime");
		_add_material_ranges(fields, String());
		_add_foliage_fields(fields, String());
		Dictionary schema = _schema(p_name, fields);
		schema["material_links"] = _preset_link_fields();
		return schema;
	}
	if (p_name == "environment") {
		Dictionary wrapper;
		wrapper["environment"] = StudioScene3D::default_environment();
		Dictionary fields;
		_add_fields(fields, wrapper, String(), String(), "runtime");
		_add_optional_fields(fields, false);
		return _schema(p_name, fields);
	}
	if (p_name == "event_commands") {
		Dictionary schema;
		schema["ok"] = true;
		schema["schema_version"] = SCHEMA_VERSION;
		schema["name"] = p_name;
		schema["commands"] = StudioEventsPage::get_command_schema();
		schema["block_rows"] = "if / choice / random_branch blocks close with {\"cmd\": \"end\"}; else and when rows divide them.";
		return schema;
	}
	if (p_name == "event_render") {
		return get_video_schema();
	}
	Dictionary result;
	result["ok"] = false;
	result["error"] = vformat("Unknown schema \"%s\". One of: %s.", p_name, String(", ").join(get_schema_names()));
	return result;
}

Dictionary StudioAI::write_schemas(const String &p_folder) {
	Dictionary result;
	result["ok"] = false;
	if (!p_folder.begins_with("res://") || p_folder.contains("..")) {
		result["error"] = "The folder must be inside res://.";
		return result;
	}
	DirAccess::make_dir_recursive_absolute(p_folder);
	PackedStringArray written;
	for (const String &name : get_schema_names()) {
		const String file_name = (name == "scene" || name == "map" || name == "prop" || name == "material" || name == "environment") ? name + "_schema.json" : name + ".json";
		const String path = p_folder.path_join(file_name);
		Dictionary schema = get_schema(name);
		if (name == "engine_capabilities") {
			schema.erase("renderer"); // Depends on the run, so it would churn the file.
		}
		schema.erase("ok");
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		if (file.is_null()) {
			result["error"] = vformat("Can't write %s.", path);
			return result;
		}
		file->store_string(JSON::stringify(schema, "\t", false) + "\n");
		written.push_back(path);
	}
	result["ok"] = true;
	result["written"] = written;
	return result;
}
