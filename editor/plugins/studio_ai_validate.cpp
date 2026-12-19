/**************************************************************************/
/*  studio_ai_validate.cpp                                                */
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

// Read-only diagnostics. Links, missing files and IDs come from the Problem Checker; the spatial checks use
// the same bounds and walk solids Play does. An "error" is definitely wrong; a "warning" with "heuristic"
// true may be intended (overlaps and floating scenery are legitimate, above all in Side Scroll).

#include "studio_ai.h"

#include "studio_editor_plugin.h"
#include "studio_problem_checker.h"
#include "studio_foliage.h"
#include "studio_interchange.h"
#include "studio_material_presets.h"
#include "studio_prop_builder.h"
#include "studio_prop_shapes.h"
#include "studio_scene3d_builder.h"
#include "studio_walk_check.h"

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "scene/resources/gradient_texture.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"

namespace {

constexpr int MAX_DIAGNOSTICS = 500;
constexpr real_t CONTACT = 0.05; // Metres of gap or penetration that still counts as touching.
constexpr real_t GRID_CELL = 4.0;
constexpr int GRID_MAX_CELLS = 64; // Larger objects are compared with everything instead.
constexpr int SHADOW_LIGHT_BUDGET = 8;
constexpr int LOCAL_LIGHT_BUDGET = 32;

struct Report {
	Array diagnostics;
	String path;
	int errors = 0;
	int warnings = 0;
	bool verify_checksums = false;
	PackedStringArray asset_problems; // Kept apart from diagnostics, which are capped.

	void add(bool p_error, const String &p_code, const String &p_message, const String &p_object = String(), bool p_heuristic = false, const String &p_path = String()) {
		(p_error ? errors : warnings)++;
		if (diagnostics.size() >= MAX_DIAGNOSTICS) {
			return;
		}
		Dictionary entry;
		entry["severity"] = p_error ? "error" : "warning";
		entry["code"] = p_code;
		entry["object_id"] = p_object;
		entry["path"] = p_path.is_empty() ? path : p_path;
		entry["message"] = p_message;
		entry["heuristic"] = p_heuristic;
		diagnostics.push_back(entry);
	}

	Dictionary result(const String &p_target) const {
		Dictionary out;
		out["ok"] = true;
		out["schema_version"] = StudioAI::SCHEMA_VERSION;
		out["target"] = p_target;
		out["passed"] = errors == 0;
		out["errors"] = errors;
		out["warnings"] = warnings;
		out["truncated"] = errors + warnings > diagnostics.size();
		out["diagnostics"] = diagnostics;
		out["asset_problems"] = asset_problems;
		out["renderer"] = GLOBAL_GET("rendering/renderer/rendering_method");
		return out;
	}
};

Dictionary _fail(const String &p_error) {
	Dictionary result;
	result["ok"] = false;
	result["error"] = p_error;
	return result;
}

Dictionary _dict(const Variant &p_value) {
	return p_value.get_type() == Variant::DICTIONARY ? Dictionary(p_value) : Dictionary();
}

Array _array(const Variant &p_value) {
	return p_value.get_type() == Variant::ARRAY ? Array(p_value) : Array();
}

bool _is_number(const Variant &p_value) {
	return (p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT) && Math::is_finite(double(p_value));
}

// Parses p_path into r_data, reporting why not.
bool _read(Report &r_report, const String &p_path, Dictionary &r_data) {
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(FileAccess::get_file_as_string(p_path)) != OK) {
		r_report.add(true, "INVALID_JSON", vformat("Line %d: %s.", json->get_error_line(), json->get_error_message()));
		return false;
	}
	if (json->get_data().get_type() != Variant::DICTIONARY) {
		r_report.add(true, "INVALID_JSON", "The file isn't a JSON object.");
		return false;
	}
	r_data = json->get_data();
	return true;
}

// Keys of p_item that nothing reads: not a key of p_known and not in the comma-separated p_extra.
void _unknown_fields(Report &r_report, const Dictionary &p_item, const Dictionary &p_known, const String &p_extra, const String &p_object, const String &p_where) {
	const PackedStringArray extra = p_extra.split(",", false);
	const Array keys = p_item.keys();
	for (const Variant &key_value : keys) {
		const String key = key_value;
		if (!p_known.has(key) && !extra.has(key)) {
			r_report.add(false, "UNKNOWN_FIELD", vformat("%s has a field the Studio doesn't read: \"%s\".", p_where, key), p_object, true);
		}
	}
}

// Paths that only work on this computer, anywhere in a file.
void _check_absolute_paths(Report &r_report, const Variant &p_value, const String &p_object) {
	if (p_value.get_type() == Variant::DICTIONARY) {
		const Dictionary dict = p_value;
		const String object = String(dict.get("id", p_object));
		const Array keys = dict.keys();
		for (const Variant &key : keys) {
			_check_absolute_paths(r_report, dict[key], object);
		}
	} else if (p_value.get_type() == Variant::ARRAY) {
		const Array array = p_value;
		for (const Variant &item : array) {
			_check_absolute_paths(r_report, item, p_object);
		}
	} else if (p_value.get_type() == Variant::STRING && StudioInterchange::is_absolute_path(p_value)) {
		r_report.add(false, "ABSOLUTE_PATH", vformat("\"%s\" only works on this computer; use a res:// path.", String(p_value)), p_object);
	}
}

// "studio_requires" (names of features the file uses) and portable paths.
void _check_interchange(Report &r_report, const Dictionary &p_data) {
	if (p_data.has("studio_requires")) {
		const Variant requires_value = p_data["studio_requires"];
		bool valid = requires_value.get_type() == Variant::ARRAY;
		const PackedStringArray known = StudioInterchange::get_known_features();
		for (const Variant &name : _array(requires_value)) {
			if (name.get_type() != Variant::STRING) {
				valid = false;
			} else if (!known.has(name)) {
				r_report.add(false, "UNSUPPORTED_FEATURE", vformat("This file uses \"%s\", which this build doesn't know. Saving keeps the name, but may not keep how it behaves.", String(name)));
			}
		}
		if (!valid) {
			r_report.add(false, "INVALID_REQUIRES", "\"studio_requires\" must be a list of names.");
		}
	}
	_check_absolute_paths(r_report, p_data, String());
}

// A string setting that must be one of p_choices ("a|b"), or absent / empty.
void _check_choice(Report &r_report, const Dictionary &p_item, const String &p_key, const String &p_choices, const String &p_object) {
	const String value = p_item.get(p_key, String());
	if (!value.is_empty() && !p_choices.split("|").has(value)) {
		r_report.add(false, "INVALID_ENUM", vformat("\"%s\" is \"%s\"; expected %s. It is ignored.", p_key, value, p_choices.replace("|", ", ")), p_object);
	}
}

// Phase 6A.
void _check_bool(Report &r_report, const Dictionary &p_item, const String &p_key, const String &p_object) {
	if (p_item.has(p_key) && p_item[p_key].get_type() != Variant::BOOL) {
		r_report.add(false, "INVALID_TYPE", vformat("\"%s\" must be true or false.", p_key), p_object);
	}
}

void _check_facing(Report &r_report, const Dictionary &p_item, const String &p_key, const String &p_object) {
	const Variant value = p_item.get(p_key, Variant());
	if (value.get_type() != Variant::NIL && !StudioScene3D::is_facing(value) && !(value.get_type() == Variant::STRING && String(value).is_empty())) {
		r_report.add(false, "INVALID_FACING", vformat("\"%s\" is \"%s\"; expected down, up, left or right. It is ignored.", p_key, String(value)), p_object);
	}
}

// Doors, camera bounds and, from the Player Spawn, what can be walked to.
void _check_traversal(Report &r_report, const Dictionary &p_raw, const Dictionary &p_scene, bool p_map, const Vector<StudioScene3D::WalkSolid> &p_solids) {
	const real_t floor_height = p_scene["floor_height"];
	_check_bool(r_report, p_raw, "ground_snap", String());
	_check_bool(r_report, p_raw, "walk_slide", String());
	if (p_raw.has("camera_bounds")) {
		Vector2 low;
		Vector2 high;
		if (!StudioScene3D::read_camera_bounds(p_raw, low, high)) {
			r_report.add(true, "INVALID_CAMERA_BOUNDS", "camera_bounds is {\"min\": [x, z], \"max\": [x, z]}. It is ignored.");
		} else {
			const Dictionary bounds = p_raw["camera_bounds"];
			const Array a = bounds["min"];
			const Array b = bounds["max"];
			if (double(a[0]) >= double(b[0]) || double(a[1]) >= double(b[1])) {
				r_report.add(false, "CAMERA_BOUNDS_DEGENERATE", "camera_bounds min isn't below max on X and Z. Reversed corners are swapped; an axis with no width holds the camera.");
			}
		}
	}

	const Array objects = p_scene.get("objects", Array());
	HashSet<String> own_doors;
	for (const Variant &value : objects) {
		const Dictionary object = _dict(value);
		const String door = object.get("door_id", String());
		if (String(object.get("kind", "")) != "trigger_3d" || String(object.get("trigger_type", "")) != "exit" || door.is_empty()) {
			continue;
		}
		if (own_doors.has(door)) {
			r_report.add(false, "DOOR_DUPLICATE_ID", vformat("Two exits here are door %s; only the first is arrived at.", door), object.get("id", String()));
		}
		own_doors.insert(door);
		const Vector3 size = StudioScene3D::get_vec3(object, "size", Vector3(1, 2, 1));
		const Vector3 arrival = StudioScene3D::lift_to_terrain(p_solids, StudioScene3D::get_vec3(object, "position") - Vector3(0, size.y * 0.5, 0));
		if (StudioScene3D::probe_walk(p_solids, arrival, floor_height).blocked) {
			r_report.add(false, "DOOR_ARRIVAL_BLOCKED", vformat("Solid geometry is where the player arrives through door %s.", door), object.get("id", String()), true);
		}
	}
	const Array areas = StudioDoors::list_areas();
	const String own_kind = p_map ? "map" : "scene";
	const String own_id = p_scene.get("id", String());
	for (const Variant &value : objects) {
		const Dictionary object = _dict(value);
		if (String(object.get("kind", "")) != "trigger_3d" || String(object.get("trigger_type", "")) != "exit") {
			continue;
		}
		const String id = object.get("id", String());
		const String door = object.get("door_id", String());
		const String target = object.get("target_door", String());
		bool found = target.is_empty() || own_doors.has(target);
		for (const Variant &entry_value : areas) {
			const Dictionary entry = entry_value;
			if (String(entry["kind"]) == own_kind && String(entry["id"]) == own_id) {
				continue; // This area as saved: what is being validated replaces it.
			}
			const PackedStringArray doors = entry["doors"];
			found = found || doors.has(target);
			if (!door.is_empty() && doors.has(door)) {
				r_report.add(false, "DOOR_DUPLICATE_ID", vformat("Door %s is also in %s %s.", door, String(entry["kind"]), String(entry["id"])), id);
			}
		}
		if (!found) {
			r_report.add(true, "DOOR_TARGET_MISSING", vformat("No scene or map has door %s.", target), id);
		}
	}

	for (const Variant &value : objects) {
		const Dictionary object = _dict(value);
		if (String(object.get("kind", "")) != "npc") {
			continue;
		}
		Vector3 feet = StudioScene3D::get_vec3(object, "position");
		if (StudioScene3D::ground_snap_enabled(p_scene, object)) {
			feet = StudioScene3D::lift_to_terrain(p_solids, feet);
		}
		const StudioScene3D::WalkProbe probe = StudioScene3D::probe_walk(p_solids, feet, floor_height);
		const real_t gap = probe.has_ground ? feet.y - probe.ground : real_t(-1000);
		const bool snapped = StudioScene3D::ground_snap_enabled(p_scene, object) && probe.has_ground && Math::abs(gap) <= StudioScene3D::WALK_STEP_HEIGHT;
		if (Math::abs(gap) > real_t(0.1) && !snapped) {
			r_report.add(false, "NPC_OFF_GROUND", !probe.has_ground ? String("This NPC stands under the floor.") : vformat("This NPC stands %.2f m %s the ground.", Math::abs(gap), gap > 0 ? "above" : "below"), object.get("id", String()), true);
		}
	}

	const AABB walk = StudioWalkCheck::walk_bounds(p_scene);
	if (walk.size.x > StudioWalkCheck::REACH_MAX_SIDE || walk.size.z > StudioWalkCheck::REACH_MAX_SIDE) {
		r_report.add(false, "WALK_BOUNDS_SUSPECT", vformat("The walk limits are %.0f x %.0f m (a far or very large object widens automatic limits). Set Walk Bounds; path checks only cover the area around the spawn.", walk.size.x, walk.size.z), String(), true);
	}
	StudioWalkCheck::Reach reach;
	StudioWalkCheck::flood(p_scene, p_solids, reach);
	if (reach.truncated) {
		return; // Only part of the area was checked: nothing is called unreachable.
	}
	const bool free_movement = String(p_scene.get("movement", "side")) == "free";
	const real_t covered = reach.nodes.size() * reach.cell * (free_movement ? reach.cell : real_t(1));
	if (covered < (free_movement ? real_t(2.0) : real_t(1.5))) {
		r_report.add(false, "SPAWN_ENCLOSED", "The player can barely move from the Player Spawn.", String(), true);
		return; // Everything else would be unreachable for the same reason.
	}
	const bool use_bounds = p_scene["use_bounds"];
	for (const Variant &value : objects) {
		const Dictionary object = _dict(value);
		const String kind = object.get("kind", String());
		const String id = object.get("id", String());
		if (kind == "npc" && !String(object.get("event_id", "")).is_empty()) {
			if (!StudioWalkCheck::reaches_point(reach, StudioScene3D::get_vec3(object, "position"), object.get("interact_radius", 1.2))) {
				r_report.add(false, "NPC_UNREACHABLE", "The player can't walk within reach of this NPC from the spawn.", id, true);
			}
		} else if (kind == "trigger_3d" && String(object.get("trigger_type", "")) == "exit" && String(object.get("attach_to", "")).is_empty()) {
			const Vector3 at = StudioScene3D::get_vec3(object, "position");
			const Vector3 half = StudioScene3D::get_vec3(object, "size", Vector3(1, 2, 1)) * 0.5;
			const bool outside = use_bounds && (at.x + half.x < walk.position.x || at.x - half.x > walk.get_end().x || at.z + half.z < walk.position.z || at.z - half.z > walk.get_end().z);
			// An exit that only marks where a door arrives needn't be walked into.
			const bool leads = !String(object.get("target_door", "")).is_empty() || !String(object.get("target_scene", "")).is_empty();
			if (!outside && leads && !StudioWalkCheck::reaches_box(reach, object)) {
				r_report.add(false, "EXIT_UNREACHABLE", "The player can't walk into this exit from the spawn.", id, true);
			}
		}
	}
}

// The optional lighting / atmosphere settings and camera.dof, as written in the file.
void _check_optional_settings(Report &r_report, const Dictionary &p_raw, const String &p_renderer) {
	int count = 0;
	const StudioScene3D::NumberRange *ranges = StudioScene3D::get_number_ranges(count);
	for (int i = 0; i < count; i++) {
		const Vector<String> path = String(ranges[i].path).split(".");
		const bool optional = path.size() > 2 && (path[0] == "camera" || (path[1] != "sky" && path[1] != "glow" && path[1] != "ssao" && path[1] != "ssil"));
		if (!optional) {
			continue;
		}
		Dictionary block = p_raw;
		for (int k = 0; k < path.size() - 1; k++) {
			block = _dict(block.get(path[k], Variant()));
		}
		const String key = path[path.size() - 1];
		if (!block.has(key)) {
			continue;
		}
		const Variant value = block[key];
		if (!_is_number(value)) {
			r_report.add(false, "INVALID_VALUE", vformat("%s must be a number; the default is used.", ranges[i].path), String());
		} else if (double(value) < ranges[i].min || double(value) > ranges[i].max) {
			r_report.add(false, "OUT_OF_RANGE", vformat("%s is outside %s to %s and will be clamped.", ranges[i].path, String::num(ranges[i].min), String::num(ranges[i].max)), String());
		}
	}

	const Dictionary environment = _dict(p_raw.get("environment", Variant()));
	_check_choice(r_report, environment, "ambient_source", "background|disabled|color|sky", String());
	_check_choice(r_report, environment, "reflected_light_source", "background|disabled|sky", String());

	const Dictionary adjustments = _dict(environment.get("adjustments", Variant()));
	const String lut = adjustments.get("color_correction", String());
	if (!lut.is_empty()) {
		if (!lut.begins_with("res://") || !ResourceLoader::exists(lut)) {
			r_report.add(false, "MISSING_LUT", vformat("Color correction \"%s\" doesn't exist; it is ignored.", lut), String());
		} else {
			const Ref<Resource> resource = ResourceLoader::load(lut);
			if (Object::cast_to<Texture3D>(resource.ptr()) == nullptr && Object::cast_to<GradientTexture1D>(resource.ptr()) == nullptr) {
				r_report.add(false, "INVALID_LUT", vformat("Color correction \"%s\" isn't a Texture3D or GradientTexture1D; it is ignored.", lut), String());
			}
		}
	}

	const Dictionary dof = _dict(_dict(p_raw.get("camera", Variant())).get("dof", Variant()));
	const Dictionary near_side = _dict(dof.get("near", Variant()));
	const Dictionary far_side = _dict(dof.get("far", Variant()));
	const bool near_on = bool(near_side.get("enabled", false));
	const bool far_on = bool(far_side.get("enabled", false));
	if (near_on && far_on && double(near_side.get("distance", 5.0)) >= double(far_side.get("distance", 13.0))) {
		r_report.add(false, "DOF_OVERLAP", "camera.dof.near.distance isn't below far.distance: everything is blurred.", String());
	}

	if (p_renderer != "forward_plus") {
		for (const char *effect : { "ssr", "sdfgi", "volumetric_fog" }) {
			if (bool(_dict(environment.get(effect, Variant())).get("enabled", false))) {
				r_report.add(false, "RENDERER_UNSUPPORTED", vformat("environment.%s only renders with Forward+; the project uses %s.", effect, p_renderer));
			}
		}
		if (near_on || far_on) {
			r_report.add(false, "RENDERER_UNSUPPORTED", vformat("camera.dof may not render with %s; use Forward+.", p_renderer));
		}
	}
}

void _check_vector(Report &r_report, const Dictionary &p_item, const String &p_key, const String &p_object) {
	if (!p_item.has(p_key)) {
		return;
	}
	const Array value = _array(p_item[p_key]);
	if (value.size() != 3 || !_is_number(value[0]) || !_is_number(value[1]) || !_is_number(value[2])) {
		r_report.add(true, "INVALID_TRANSFORM", vformat("\"%s\" must be three finite numbers.", p_key), p_object);
	}
}

// A referenced source file: missing, unimported, stale or failed. Each path is reported once per p_object.
void _check_asset(Report &r_report, const String &p_asset, const String &p_object, const String &p_what, HashMap<String, String> &r_statuses) {
	if (p_asset.is_empty()) {
		return;
	}
	if (!r_statuses.has(p_asset)) {
		r_statuses[p_asset] = StudioAI::import_status(p_asset, r_report.verify_checksums);
		if (r_statuses[p_asset] != "ok") {
			r_report.asset_problems.push_back(r_statuses[p_asset] + ": " + p_asset);
		}
	}
	const String status = r_statuses[p_asset];
	if (status == "missing") {
		r_report.add(true, "MISSING_ASSET", vformat("%s %s is missing.", p_what, p_asset), p_object);
	} else if (status == "unimported") {
		r_report.add(true, "UNIMPORTED_ASSET", vformat("%s %s hasn't been imported.", p_what, p_asset), p_object);
	} else if (status == "error") {
		r_report.add(true, "IMPORT_FAILED", vformat("%s %s failed to import.", p_what, p_asset), p_object);
	} else if (status == "stale") {
		r_report.add(false, "STALE_IMPORT", vformat("%s %s changed since it was imported.", p_what, p_asset), p_object);
	}
}

// A part's preset links. A preset that's gone is a warning: the part's saved values still render.
void _check_preset_links(Report &r_report, const Dictionary &p_part, const String &p_object) {
	const Dictionary material = _dict(p_part.get("material", Variant()));
	const String part_name = p_part.get("name", String());
	const Dictionary face_presets = _dict(material.get("face_presets", Variant()));
	Array links;
	if (material.has("preset")) {
		links.push_back(material["preset"]);
	}
	links.append_array(face_presets.values());
	for (const Variant &link : links) {
		const String id = link.get_type() == Variant::STRING ? String(link) : String();
		if (!StudioMaterialPresets::is_valid_id(id)) {
			r_report.add(true, "INVALID_PRESET_ID", vformat("Part \"%s\" links \"%s\": preset IDs are lowercase a-z, 0-9 and _.", part_name, String(link)), p_object);
		} else if (StudioMaterialPresets::find(id).is_empty()) {
			r_report.add(false, "UNKNOWN_PRESET", vformat("Part \"%s\" links the material preset \"%s\", which doesn't exist.", part_name, id), p_object);
		}
	}
	for (const Variant &key : _array(material.get("preset_overrides", Variant()))) {
		if (!StudioMaterialPresets::get_keys().has(String(key))) {
			r_report.add(false, "UNKNOWN_OVERRIDE", vformat("Part \"%s\" overrides \"%s\", which isn't a preset key.", part_name, String(key)), p_object);
		}
	}
	const PackedStringArray faces = StudioPropBuilder::get_faces(p_part.get("shape", String()));
	const Array face_keys = face_presets.keys();
	for (const Variant &face : face_keys) {
		if (!faces.has(String(face))) {
			r_report.add(false, "UNKNOWN_FACE", vformat("Part \"%s\" has a face preset for \"%s\", which its shape doesn't have.", part_name, String(face)), p_object);
		}
	}
}

// "shape_params" as written: normalize() would quietly drop or clamp a wrong value.
void _check_shape_params(Report &r_report, const Dictionary &p_part, const String &p_object) {
	const String shape = p_part.get("shape", String());
	const Variant stored = p_part.get("shape_params", Variant());
	const String part_name = p_part.get("name", String());
	if (stored.get_type() != Variant::NIL && stored.get_type() != Variant::DICTIONARY) {
		r_report.add(true, "INVALID_SHAPE_PARAMS", vformat("Part \"%s\": shape_params is an object.", part_name), p_object);
		return;
	}
	const Dictionary params = _dict(stored);
	int count = 0;
	const StudioPropShapes::Spec *specs = StudioPropShapes::get_specs(shape, count);
	const Dictionary full = StudioPropShapes::params(shape, params);
	for (const Variant &key : params.keys()) {
		if (!full.has(key)) {
			r_report.add(false, "UNKNOWN_SHAPE_PARAM", vformat("Part \"%s\": a %s has no \"%s\" parameter.", part_name, shape, String(key)), p_object);
		}
	}
	for (int i = 0; i < count; i++) {
		if (!params.has(specs[i].key)) {
			continue;
		}
		const Variant written = params[specs[i].key];
		// JSON numbers arrive as floats, so numbers are compared by value.
		const bool numbers = (written.get_type() == Variant::INT || written.get_type() == Variant::FLOAT) && (specs[i].type == StudioPropShapes::PARAM_INT || specs[i].type == StudioPropShapes::PARAM_FLOAT);
		if (numbers ? !Math::is_equal_approx(double(written), double(full[specs[i].key])) : written != full[specs[i].key]) {
			const String limits = specs[i].type == StudioPropShapes::PARAM_ENUM ? String(specs[i].options) : (specs[i].type == StudioPropShapes::PARAM_BOOL ? String("true or false") : vformat("%s to %s", specs[i].min, specs[i].max));
			r_report.add(false, "SHAPE_PARAM_CLAMPED", vformat("Part \"%s\": \"%s\" is used as %s (%s).", part_name, specs[i].key, String(Variant(full[specs[i].key])), limits), p_object);
		}
	}
	if (shape == "path") {
		const Array points = _array(params.get("points", Variant()));
		if (points.size() > 64) {
			r_report.add(false, "SHAPE_PARAM_CLAMPED", vformat("Part \"%s\": only the first 64 path points are used.", part_name), p_object);
		} else if (points.size() < 2) {
			r_report.add(true, "INVALID_PATH", vformat("Part \"%s\": a path needs at least two points; a straight metre is shown.", part_name), p_object);
		} else if (bool(full["closed"]) && points.size() < 3) {
			r_report.add(false, "PATH_NOT_CLOSED", vformat("Part \"%s\": closing a path needs three points.", part_name), p_object);
		}
		for (const Variant &entry : _array(params.get("profile_points", Variant()))) {
			const Array corner = _array(entry);
			if (corner.size() < 2 || !_is_number(corner[0]) || !_is_number(corner[1]) || Math::abs(double(corner[0])) > 0.5 || Math::abs(double(corner[1])) > 0.5) {
				r_report.add(false, "SHAPE_PARAM_CLAMPED", vformat("Part \"%s\": profile_points are x,y pairs from -0.5 to 0.5.", part_name), p_object);
				break;
			}
		}
		const StudioPropShapes::PathInfo info = StudioPropShapes::path_info(StudioPropBuilder::part_size(p_part), params);
		if (info.custom_fallback) {
			r_report.add(false, "PATH_PROFILE_INVALID", vformat("Part \"%s\": the custom profile needs 3 to 16 corners that don't cross; \"rect\" is drawn.", part_name), p_object);
		}
		if (info.tight_bend) {
			r_report.add(false, "PATH_TIGHT_BEND", vformat("Part \"%s\": a bend is tighter than the profile, so it folds over on the inside.", part_name), p_object);
		}
	}
	if (shape == "stairs") {
		const Vector3 size = StudioPropBuilder::part_size(p_part);
		if (StudioPropShapes::stairs_collision(size, params) == "ramp") {
			if (size.y > size.z + 0.0001) {
				r_report.add(false, "STAIRS_STEEP_RAMP", vformat("Part \"%s\": a ramp over 45 degrees is hard or impossible to walk up.", part_name), p_object);
			}
		} else if (double(size.y) / double(full["steps"]) > 0.45) {
			r_report.add(false, "STAIRS_STEP_TOO_HIGH", vformat("Part \"%s\": steps over 0.45 m can't be walked up. Add steps.", part_name), p_object);
		}
	}
}

// On the file as written: normalize() would quietly turn a wrong value into "auto".
// A material's "foliage" block as written.
void _check_foliage(Report &r_report, const Dictionary &p_material, const String &p_object) {
	if (!p_material.has("foliage")) {
		return;
	}
	const Dictionary block = _dict(p_material["foliage"]);
	_check_choice(r_report, block, "mode", "grass|leaf|vine", p_object);
	const Dictionary normalized = StudioFoliage::normalize_block(block);
	for (const char *key : { "sway_strength", "sway_speed", "sway_frequency", "gust_strength", "backlight_strength", "alpha_scissor_threshold" }) {
		if (block.has(key) && (!_is_number(block[key]) || !Math::is_equal_approx(double(block[key]), double(normalized[key])))) {
			r_report.add(false, "FOLIAGE_VALUE_CLAMPED", vformat("foliage.%s is used as %s.", key, String::num(double(normalized[key]))), p_object);
		}
	}
}

// The optional 3D sprite keys, and what the sprite's texture import would do to pixel art.
void _check_sprite(Report &r_report, const Dictionary &p_object, const Dictionary &p_raw, const Dictionary &p_scene, const String &p_id) {
	const struct {
		const char *key;
		double min;
		double max;
	} ranges[] = { { "alpha_threshold", 0, 1 }, { "render_priority", -128, 127 }, { "sorting_offset", -1000, 1000 }, { "ground_offset_px", -512, 512 } };
	for (const auto &range : ranges) {
		const Variant value = p_raw.get(range.key, Variant());
		if (value.get_type() != Variant::NIL && (!_is_number(value) || double(value) < range.min || double(value) > range.max)) {
			r_report.add(false, "SPRITE_VALUE_CLAMPED", vformat("\"%s\" is used within %s to %s.", range.key, range.min, range.max), p_id);
		}
	}
	const struct {
		const char *key;
		const char *values;
	} choices[] = { { "alpha_cut", "discard|opaque_prepass|disabled" }, { "billboard_pivot", "center|feet" }, { "highlight", "none|hover|interact|always" } };
	for (const auto &choice : choices) {
		if (p_raw.has(choice.key) && !String(choice.values).split("|").has(String(p_raw[choice.key]))) {
			r_report.add(false, "INVALID_SPRITE", vformat("\"%s\" is one of %s; the default is used.", choice.key, choice.values), p_id);
		}
	}
	const Dictionary record = StudioScene3D::character_record(p_object);
	const Dictionary settings = StudioScene3D::sprite_settings(p_object, record);
	const String highlight = settings["highlight"];
	if (String(p_object.get("kind", "")) != "npc" && (highlight == "hover" || highlight == "interact")) {
		r_report.add(false, "SPRITE_HIGHLIGHT_IGNORED", vformat("Only an npc is hovered or interacted with: \"%s\" never shows here (use \"always\").", highlight), p_id);
	}
	String path = p_object.get("texture_path", "");
	if (path.is_empty()) {
		path = StudioScene3D::uses_rpg_sheet(p_scene) && !String(record.get("rpg_sprite_sheet", "")).is_empty() ? String(record.get("rpg_sprite_sheet", "")) : String(record.get("sprite_sheet", ""));
	}
	if (path.is_empty() || !FileAccess::exists(path + ".import")) {
		return;
	}
	const String import = FileAccess::get_file_as_string(path + ".import"); // Only read.
	if (import.contains("\ncompress/mode=2") || import.contains("\ncompress/mode=4")) {
		r_report.add(false, "SPRITE_TEXTURE_VRAM_COMPRESSED", vformat("%s is imported VRAM-compressed, which smears pixel art: set Compress > Mode to Lossless and reimport.", path), p_id);
	}
	if (bool(settings["mipmaps"]) && import.contains("\nmipmaps/generate=false")) {
		r_report.add(false, "SPRITE_MIPMAPS_MISSING", vformat("\"mipmaps\" is on but %s is imported without them (Mipmaps > Generate).", path), p_id);
	}
}

void _check_scatter(Report &r_report, const Dictionary &p_object, const String &p_id, const String &p_renderer, HashMap<String, String> &r_statuses) {
	const Dictionary settings = StudioFoliage::scatter_settings(p_object);
	const Vector3 size = StudioScene3D::get_vec3(p_object, "size", Vector3(6, 2, 6));
	if (size.x <= 0 || size.y <= 0 || size.z <= 0) {
		r_report.add(true, "INVALID_SCATTER", "A scatter's size must be above zero on every axis.", p_id);
	}
	_check_choice(r_report, p_object, "region_shape", "rect|circle", p_id);
	_check_choice(r_report, p_object, "source", "grass_clump|shrub_cluster|vine_drape|prop", p_id);
	for (const char *key : { "seed", "count", "tilt_max_deg", "min_spacing", "max_slope_deg", "visibility_range_end", "visibility_range_fade_margin" }) {
		const Variant value = p_object.get(key, Variant());
		if (value.get_type() != Variant::NIL && (!_is_number(value) || !Math::is_equal_approx(double(value), double(settings[key])))) {
			r_report.add(false, "SCATTER_VALUE_CLAMPED", vformat("\"%s\" is used as %s.", key, String::num(double(settings[key]))), p_id);
		}
	}
	for (const char *key : { "scale_range", "yaw_range_deg" }) {
		const Variant value = p_object.get(key, Variant());
		const Vector2 used = settings[key];
		const Array pair = _array(value);
		if (value.get_type() != Variant::NIL && (pair.size() != 2 || !_is_number(pair[0]) || !_is_number(pair[1]) || !Math::is_equal_approx(double(pair[0]), double(used.x)) || !Math::is_equal_approx(double(pair[1]), double(used.y)))) {
			r_report.add(false, "SCATTER_VALUE_CLAMPED", vformat("\"%s\" is [min, max]; it is used as [%s, %s].", key, String::num(used.x), String::num(used.y)), p_id);
		}
	}
	const int count = settings["count"];
	if (count > StudioFoliage::WARN_COUNT) {
		r_report.add(false, "SCATTER_DENSE", vformat("%d instances in one scatter (guideline for an RTX 3050: %d).", count, StudioFoliage::WARN_COUNT), p_id, true);
	}
	if (bool(settings["cast_shadow"]) && count > StudioFoliage::WARN_SHADOW_COUNT) {
		r_report.add(false, "SCATTER_SHADOWS", vformat("Shadows from %d instances (guideline: %d).", count, StudioFoliage::WARN_SHADOW_COUNT), p_id, true);
	}

	const String source = settings["source"];
	const Dictionary material = _dict(p_object.get("material", Variant()));
	double backlight = 0.0;
	if (source == "prop") {
		const String prop_id = settings["prop_id"];
		if (prop_id.is_empty() || StudioPropBuilder::resolve_prop_id(prop_id).is_empty()) {
			r_report.add(true, "SCATTER_MISSING_PROP", vformat("Source is \"prop\" but there is no prop \"%s\"; the scatter is empty.", prop_id), p_id);
		} else {
			String error;
			if (StudioScene3D::scatter_prop_mesh(prop_id, error).is_null()) {
				r_report.add(true, "SCATTER_UNSUPPORTED_PROP", vformat("Prop \"%s\" can't be scattered: %s.", prop_id, error), p_id);
			}
		}
		if (!material.is_empty()) {
			r_report.add(false, "SCATTER_MATERIAL_IGNORED", "A prop source keeps its own materials; \"material\" is only used by the built-in sources.", p_id);
		}
	} else {
		_check_foliage(r_report, material, p_id);
		_check_asset(r_report, material.get("texture_path", String()), p_id, "Texture", r_statuses);
		_check_asset(r_report, material.get("normal_texture_path", String()), p_id, "Texture", r_statuses);
		if (material.has("foliage")) {
			const Dictionary block = StudioFoliage::normalize_block(material["foliage"]);
			backlight = block["backlight_strength"];
			const String mode = block["mode"];
			if (bool(block["enabled"]) && (source == "vine_drape") != (mode == "vine")) {
				r_report.add(false, "FOLIAGE_MODE_MISMATCH", vformat("foliage.mode \"%s\" on %s sways from the wrong end.", mode, source), p_id);
			}
		}
	}
	if (p_renderer == "gl_compatibility" && (count > StudioFoliage::WARN_COUNT || backlight > 0.0)) {
		r_report.add(false, "SCATTER_COMPATIBILITY", "Compatibility renderer: keep scatter counts low and check backlit foliage by eye.", p_id, true);
	}
}

void _check_material_enums(Report &r_report, const Dictionary &p_prop, const String &p_object) {
	for (const Variant &value : _array(p_prop.get("parts", Variant()))) {
		const Dictionary part = _dict(value);
		const Dictionary material = _dict(part.get("material", Variant()));
		const String part_name = part.get("name", String());
		_check_shape_params(r_report, part, p_object);
		_check_foliage(r_report, material, p_object);
		if (material.has("transparency") && !StudioPropBuilder::get_transparency_modes().has(String(material["transparency"]))) {
			r_report.add(true, "INVALID_TRANSPARENCY", vformat("Part \"%s\": transparency is one of %s.", part_name, String(", ").join(StudioPropBuilder::get_transparency_modes())), p_object);
		}
		if (material.has("cull_mode") && !StudioPropBuilder::get_cull_modes().has(String(material["cull_mode"]))) {
			r_report.add(true, "INVALID_CULL_MODE", vformat("Part \"%s\": cull_mode is one of %s.", part_name, String(", ").join(StudioPropBuilder::get_cull_modes())), p_object);
		}
	}
}

void _check_prop_assets(Report &r_report, const Dictionary &p_prop, const String &p_object, HashMap<String, String> &r_statuses) {
	if (StudioPropBuilder::is_model_prop(p_prop)) {
		_check_asset(r_report, p_prop.get("model_path", String()), p_object, "Model", r_statuses);
	}
	for (const Variant &part : _array(p_prop.get("parts", Variant()))) {
		for (const String &texture : StudioPropBuilder::part_texture_paths(_dict(part))) {
			_check_asset(r_report, texture, p_object, "Texture", r_statuses);
		}
		_check_preset_links(r_report, _dict(part), p_object);
	}
}

struct Placed {
	String id;
	AABB box;
	bool moves = false;
};

bool _overlaps_xz(const AABB &p_a, const AABB &p_b) {
	return p_a.position.x < p_b.get_end().x - CONTACT && p_b.position.x < p_a.get_end().x - CONTACT &&
			p_a.position.z < p_b.get_end().z - CONTACT && p_b.position.z < p_a.get_end().z - CONTACT;
}

// Floating, sunken and coincident objects, through a coarse grid on X/Z so big areas stay fast.
// A terrain_3d's own checks. Its "size" and "cells" are [X, Z].
void _check_terrain(Report &r_report, const Dictionary &p_raw, const String &p_id) {
	for (const char *key : { "size", "cells" }) {
		if (!p_raw.has(key)) {
			continue;
		}
		const Array pair = _array(p_raw[key]);
		if (pair.size() != 2 || !_is_number(pair[0]) || !_is_number(pair[1])) {
			r_report.add(true, "INVALID_TERRAIN", vformat("\"%s\" must be two finite numbers, [X, Z].", key), p_id);
			return;
		}
	}
	const StudioTerrain::Grid grid = StudioTerrain::read_grid(p_raw);
	const Array cells = _array(p_raw.get("cells", Variant()));
	const Array size = _array(p_raw.get("size", Variant()));
	if ((cells.size() == 2 && (double(cells[0]) != grid.nx || double(cells[1]) != grid.nz)) || (size.size() == 2 && (Math::abs(double(size[0]) - grid.width) > 0.0001 || Math::abs(double(size[1]) - grid.depth) > 0.0001))) {
		r_report.add(false, "TERRAIN_CLAMPED", vformat("Terrain is used as %d x %d cells over %.2f x %.2f m (1-%d cells, each at least %.2f m, up to %.0f m).", grid.nx, grid.nz, grid.width, grid.depth, StudioTerrain::MAX_CELLS, StudioTerrain::MIN_CELL, StudioTerrain::MAX_SIZE), p_id);
	}
	const Variant stored = p_raw.get("heights", Variant());
	const Array heights = _array(stored);
	const int count = (grid.nx + 1) * (grid.nz + 1);
	if (stored.get_type() != Variant::ARRAY || heights.size() != count) {
		r_report.add(true, "TERRAIN_HEIGHTS_LENGTH", vformat("\"heights\" must hold (cells X + 1) * (cells Z + 1) = %d numbers; it holds %d. Missing ones are 0.", count, heights.size()), p_id);
	}
	bool numbers = true;
	bool in_range = true;
	for (int i = 0; i < heights.size(); i++) {
		numbers = numbers && _is_number(heights[i]);
		in_range = in_range && (!_is_number(heights[i]) || Math::abs(double(heights[i])) <= StudioTerrain::MAX_HEIGHT);
	}
	if (!numbers) {
		r_report.add(true, "TERRAIN_HEIGHTS_VALUE", "\"heights\" holds a value that isn't a finite number; it is read as 0.", p_id);
	}
	if (!in_range) {
		r_report.add(false, "TERRAIN_HEIGHT_RANGE", vformat("Heights are clamped to %.0f m either way.", StudioTerrain::MAX_HEIGHT), p_id);
	}
	double steepest = 0;
	double share = 0;
	StudioTerrain::slope_stats(grid, StudioScene3D::WALK_MAX_SLOPE_DEGREES, steepest, share);
	if (share > 0) {
		r_report.add(false, "TERRAIN_STEEP", vformat("%.1f%% of the triangles are steeper than %.0f degrees (up to %.0f): they can't be walked up.", share * 100.0, double(StudioScene3D::WALK_MAX_SLOPE_DEGREES), steepest), p_id, true);
	}
	for (const char *key : { "rotation_deg", "scale" }) {
		const Array value = _array(p_raw.get(key, Variant()));
		const double neutral = String(key) == "scale" ? 1.0 : 0.0;
		for (int i = 0; i < value.size(); i++) {
			if (_is_number(value[i]) && !Math::is_equal_approx(double(value[i]), neutral)) {
				r_report.add(false, "TERRAIN_TRANSFORM_IGNORED", vformat("Terrain is never rotated or scaled; \"%s\" is ignored.", key), p_id);
				break;
			}
		}
	}
}

// Collidable patches that overlap in XZ, and the total mesh density.
void _check_terrain_area(Report &r_report, const Array &p_objects) {
	Vector<Rect2> rects;
	Vector<String> ids;
	int triangles = 0;
	for (int i = 0; i < p_objects.size(); i++) {
		const Dictionary object = _dict(p_objects[i]);
		if (String(object.get("kind", "")) != "terrain_3d") {
			continue;
		}
		const StudioTerrain::Grid grid = StudioTerrain::read_grid(object);
		triangles += grid.nx * grid.nz * 2;
		if (!object.get("has_collision", true).booleanize()) {
			continue;
		}
		const Rect2 rect(grid.origin.x - grid.width * 0.5, grid.origin.z - grid.depth * 0.5, grid.width, grid.depth);
		const String id = object.get("id", String());
		for (int k = 0; k < rects.size(); k++) {
			const Rect2 both = rects[k].intersection(rect);
			if (both.size.x > 0.001 && both.size.y > 0.001) {
				r_report.add(false, "TERRAIN_OVERLAP", vformat("Terrain %s and %s overlap: where they do, the higher surface is the ground.", ids[k], id), id);
			}
		}
		rects.push_back(rect);
		ids.push_back(id);
	}
	if (triangles > 65536) {
		r_report.add(false, "TERRAIN_DENSE", vformat("%d terrain triangles in this area (guideline: 65536).", triangles), String(), true);
	}
}

void _check_placement(Report &r_report, const Vector<Placed> &p_placed, real_t p_floor_height, const Vector<StudioScene3D::WalkSolid> &p_solids) {
	HashMap<Vector2i, Vector<int>> cells;
	Vector<int> large;
	Vector<Rect2i> spans;
	spans.resize(p_placed.size());
	for (int i = 0; i < p_placed.size(); i++) {
		const AABB &box = p_placed[i].box;
		const Vector2i from(int(Math::floor(box.position.x / GRID_CELL)), int(Math::floor(box.position.z / GRID_CELL)));
		const Vector2i to(int(Math::floor(box.get_end().x / GRID_CELL)), int(Math::floor(box.get_end().z / GRID_CELL)));
		spans.write[i] = Rect2i(from, to - from);
		if (int64_t(to.x - from.x + 1) * int64_t(to.y - from.y + 1) > GRID_MAX_CELLS) {
			large.push_back(i);
			continue;
		}
		for (int x = from.x; x <= to.x; x++) {
			for (int z = from.y; z <= to.y; z++) {
				cells[Vector2i(x, z)].push_back(i);
			}
		}
	}
	for (int i = 0; i < p_placed.size(); i++) {
		const Placed &item = p_placed[i];
		HashSet<int> near;
		for (int index : large) {
			near.insert(index);
		}
		if (large.has(i)) {
			for (int j = 0; j < p_placed.size(); j++) {
				near.insert(j);
			}
		} else {
			const Vector2i from = spans[i].position;
			const Vector2i to = from + spans[i].size;
			for (int x = from.x; x <= to.x; x++) {
				for (int z = from.y; z <= to.y; z++) {
					for (int index : cells[Vector2i(x, z)]) {
						near.insert(index);
					}
				}
			}
		}
		const real_t bottom = item.box.position.y;
		// Terrain under the box's centre stands in for the floor.
		real_t p_floor = p_floor_height;
		double terrain_y = 0;
		if (StudioScene3D::terrain_height(p_solids, item.box.get_center().x, item.box.get_center().z, terrain_y)) {
			p_floor = terrain_y;
		}
		bool supported = bottom <= p_floor + CONTACT;
		for (int j : near) {
			if (j == i) {
				continue;
			}
			const Placed &other = p_placed[j];
			// Resting on, or set into, something below or around it.
			if (!supported && _overlaps_xz(item.box, other.box) && other.box.position.y < bottom && other.box.get_end().y >= bottom - CONTACT) {
				supported = true;
			}
			if (j < i) {
				continue;
			}
			const bool same_box = item.box.position.distance_to(other.box.position) < 0.01 && item.box.size.distance_to(other.box.size) < 0.01;
			const bool flat_pair = item.box.size.y < CONTACT && other.box.size.y < CONTACT && Math::abs(item.box.position.y - other.box.position.y) < 0.002 && _overlaps_xz(item.box, other.box);
			if (same_box || flat_pair) {
				r_report.add(false, "Z_FIGHT_RISK", vformat("%s and %s occupy the same %s.", item.id, other.id, same_box ? "space" : "plane"), item.id, true);
			}
		}
		if (!supported && !item.moves) {
			r_report.add(false, "FLOATING", vformat("%s is %.2f m above the floor with nothing under it.", item.id, bottom - p_floor), item.id, true);
		}
		if (item.box.get_end().y < p_floor - CONTACT) {
			r_report.add(false, "SUNKEN", vformat("%s is entirely below the floor.", item.id), item.id, true);
		} else if (bottom < p_floor - MAX(real_t(0.1), item.box.size.y * real_t(0.25))) {
			r_report.add(false, "SUNKEN", vformat("%s reaches %.2f m into the floor.", item.id, p_floor - bottom), item.id, true);
		}
	}
}

void _check_3d_area(Report &r_report, const Dictionary &p_raw, bool p_map) {
	const Dictionary defaults = p_map ? StudioScene3D::default_map("", "") : StudioScene3D::default_scene("", "");
	const Dictionary scene = StudioScene3D::normalize(p_raw.duplicate(true));
	const real_t floor_height = scene["floor_height"];
	const String renderer = GLOBAL_GET("rendering/renderer/rendering_method");

	_unknown_fields(r_report, p_raw, defaults, "studio_requires,atmo_blur,atmo_grain,atmo_heat,created,floor_texture,folder,folders,god_rays,mood,start,ground_snap,walk_slide,camera_bounds", String(), "The area");
	const Dictionary environment = _dict(p_raw.get("environment", Variant()));
	Dictionary known_environment = Dictionary(defaults["environment"]).duplicate();
	known_environment.merge(StudioScene3D::optional_environment());
	known_environment["wind"] = StudioFoliage::effective_wind(Variant());
	_unknown_fields(r_report, environment, known_environment, String(), String(), "Environment");
	_check_optional_settings(r_report, p_raw, renderer);
	_check_interchange(r_report, p_raw);
	for (const char *effect : { "ssao", "ssil" }) {
		if (renderer != "forward_plus" && bool(_dict(environment.get(effect, Variant())).get("enabled", false))) {
			r_report.add(false, "RENDERER_UNSUPPORTED", vformat("environment.%s only renders with Forward+; the project uses %s.", effect, renderer));
		}
	}

	const Dictionary camera = _dict(p_raw.get("camera", Variant()));
	_check_vector(r_report, camera, "position", String());
	_check_vector(r_report, camera, "rotation_deg", String());
	for (const Variant &value : _array(camera.get("markers", Variant()))) {
		const Dictionary marker = _dict(value);
		const String id = marker.get("id", String());
		if (!marker.has("position") || !marker.has("rotation_deg")) {
			r_report.add(true, "INVALID_MARKER", "A Camera Angle Marker needs position and rotation_deg.", id);
		}
		_check_vector(r_report, marker, "position", id);
		_check_vector(r_report, marker, "rotation_deg", id);
		const Variant fov = marker.get("fov", 30.0);
		if (!_is_number(fov) || double(fov) < 1.0 || double(fov) > 179.0) {
			r_report.add(true, "INVALID_MARKER", "fov must be from 1 to 179.", id);
		}
	}

	const bool use_bounds = scene["use_bounds"];
	const Vector3 bounds_min = StudioScene3D::get_vec3(scene, "bounds_min");
	const Vector3 bounds_max = StudioScene3D::get_vec3(scene, "bounds_max");
	if (use_bounds && (bounds_min.x >= bounds_max.x || bounds_min.z >= bounds_max.z)) {
		r_report.add(true, "INVALID_BOUNDS", "bounds_min must be below bounds_max on X and Z.");
	}

	int shadow_lights = 0;
	int local_lights = 0;
	for (const Variant &value : _array(scene.get("lights", Variant()))) {
		const Dictionary light = _dict(value);
		shadow_lights += bool(light.get("shadow_enabled", false)) || bool(light.get("god_ray", false)) ? 1 : 0;
		local_lights += String(light.get("type", "")) != "directional" ? 1 : 0;
		_check_vector(r_report, light, "position", light.get("id", String()));
		for (const char *bias : { "shadow_bias", "shadow_normal_bias" }) {
			if (light.has(bias) && (!_is_number(light[bias]) || double(light[bias]) < 0.0 || double(light[bias]) > 10.0)) {
				r_report.add(false, "OUT_OF_RANGE", vformat("%s must be a number from 0 to 10.", bias), light.get("id", String()));
			}
		}
	}

	// The objects, read from the file as written so normalize()'s repairs don't hide a problem.
	const Array raw_objects = _array(p_raw.get("objects", Variant()));
	const Array objects = scene["objects"];
	Vector<Placed> placed;
	Vector<StudioScene3D::WalkSolid> solids;
	HashMap<String, String> statuses;
	const Dictionary floor_texture = _dict(p_raw.get("floor_texture", Variant()));
	if (bool(floor_texture.get("enabled", false))) {
		_check_asset(r_report, floor_texture.get("texture_path", String()), String(), "Floor texture", statuses);
	}
	HashSet<String> checked_props;
	Vector<int> spawns;
	Vector<int> exits;
	int probes = 0;
	int decals = 0;
	int scattered = 0;
	for (int i = 0; i < objects.size(); i++) {
		const Dictionary object = _dict(objects[i]);
		const Dictionary raw = i < raw_objects.size() ? _dict(raw_objects[i]) : Dictionary();
		const String kind = object.get("kind", String());
		const String id = object.get("id", String());
		Dictionary known = StudioScene3D::default_object(kind);
		const bool is_sprite = kind == "sprite_2d" || kind == "npc" || kind == "player_spawn";
		if (is_sprite) {
			for (const Variant &key : StudioScene3D::sprite_settings(Dictionary()).keys()) {
				known[key] = true;
			}
		} else if (kind == "decal_3d") {
			known["affect_sprites"] = false;
		}
		String extra = "folder_id,editor_locked,condition_switch,collision_override,prop,physics_mode,mass,friction,bounce,gravity_scale,push_impulse,media_type,media_hframes,media_vframes,media_frames,media_fps,media_loop,pixel_size";
		if (kind == "npc" || kind == "crowd_zone_3d") {
			extra += ",ground_snap";
			_check_bool(r_report, raw, "ground_snap", id);
		} else if (kind == "player_spawn") {
			extra += ",facing";
			_check_facing(r_report, raw, "facing", id);
		} else if (kind == "trigger_3d") {
			extra += ",arrival_facing";
			_check_facing(r_report, raw, "arrival_facing", id);
		}
		if (kind == "npc") {
			_check_facing(r_report, raw, "facing", id);
		}
		_unknown_fields(r_report, raw, known, extra, id, id);
		_check_vector(r_report, raw, "position", id);
		_check_vector(r_report, raw, "rotation_deg", id);
		_check_vector(r_report, raw, "scale", id);
		// A tile's size is [width, height]; a box object's is [x, y, z].
		if (kind == "terrain_3d") {
			// [X, Z]: _check_terrain().
		} else if (kind != "tile_3d") {
			_check_vector(r_report, raw, "size", id);
		} else if (raw.has("size")) {
			const Array size = _array(raw["size"]);
			if (size.size() != 2 || !_is_number(size[0]) || !_is_number(size[1])) {
				r_report.add(true, "INVALID_TRANSFORM", "A tile's \"size\" must be two finite numbers.", id);
			}
		}
		const Vector3 scale = StudioScene3D::get_vec3(object, object.has("size") && StudioScene3D::is_box_kind(kind) ? "size" : "scale", Vector3(1, 1, 1));
		if (Math::is_zero_approx(scale.x * scale.y * scale.z)) {
			r_report.add(true, "INVALID_TRANSFORM", "Scale or size is zero on an axis.", id);
		}
		_check_asset(r_report, object.get("texture_path", String()), id, "Texture", statuses);
		if (is_sprite) {
			_check_sprite(r_report, object, raw, scene, id);
		}
		if (object.has("media_type")) {
			const int columns = object.get("media_hframes", 1);
			const int rows = object.get("media_vframes", 1);
			if (columns < 1 || rows < 1) {
				r_report.add(true, "INVALID_ANIMATION", "media_hframes and media_vframes must be at least 1.", id);
			}
		}
		if (kind == "reflection_probe") {
			probes++;
			const Vector3 size = StudioScene3D::get_vec3(object, "size");
			if (size.x <= 0 || size.y <= 0 || size.z <= 0) {
				r_report.add(true, "INVALID_PROBE", "A Reflection Probe's size must be above zero on every axis.", id);
			}
			_check_choice(r_report, raw, "update_mode", "once|always", id);
			if (String(object.get("update_mode", "once")) == "always") {
				r_report.add(false, "PROBE_ALWAYS_UPDATES", "An \"always\" probe re-renders six views every frame.", id, true);
			}
		}
		if (kind == "decal_3d") {
			decals++;
			const Vector3 size = StudioScene3D::get_vec3(object, "size");
			if (size.x <= 0 || size.y <= 0 || size.z <= 0) {
				r_report.add(true, "INVALID_DECAL", "A Decal's size must be above zero on every axis.", id);
			}
			for (const char *key : { "albedo_path", "normal_path", "orm_path", "emission_path" }) {
				_check_asset(r_report, object.get(key, String()), id, "Texture", statuses);
			}
			const bool albedo = !String(object.get("albedo_path", String())).is_empty();
			const bool surface = !String(object.get("normal_path", String())).is_empty() || !String(object.get("orm_path", String())).is_empty();
			if (!albedo && surface) {
				r_report.add(false, "DECAL_NEEDS_ALBEDO", "Normal and ORM maps only show where an albedo texture is; set one (albedo_mix 0 keeps its colour off).", id);
			} else if (!albedo && String(object.get("emission_path", String())).is_empty()) {
				r_report.add(false, "DECAL_EMPTY", "A Decal without a texture draws nothing.", id);
			}
			const Dictionary fade = _dict(object.get("distance_fade", Variant()));
			const auto range = [&](const Dictionary &p_from, const char *p_key, const String &p_name, double p_min, double p_max) {
				const Variant value = p_from.get(p_key, Variant());
				if (value.get_type() != Variant::NIL && (!_is_number(value) || double(value) < p_min || double(value) > p_max)) {
					r_report.add(false, "DECAL_VALUE_CLAMPED", vformat("\"%s\" is used within %s to %s.", p_name, p_min, p_max), id);
				}
			};
			range(object, "emission_energy", "emission_energy", 0, 16);
			range(object, "albedo_mix", "albedo_mix", 0, 1);
			range(object, "normal_fade", "normal_fade", 0, 0.999);
			range(object, "upper_fade", "upper_fade", 0, 8);
			range(object, "lower_fade", "lower_fade", 0, 8);
			range(object, "cull_mask", "cull_mask", 0, 1048575);
			range(fade, "begin", "distance_fade.begin", 0, 4096);
			range(fade, "length", "distance_fade.length", 0, 4096);
			int64_t mask = object.get("cull_mask", 1048575);
			if (!object.get("affect_sprites", false).booleanize()) {
				mask &= ~int64_t(StudioScene3D::SPRITE_LAYER);
			}
			if (mask == 0) {
				r_report.add(false, "DECAL_CULL_MASK_EMPTY", "cull_mask (without the sprite layer unless \"affect_sprites\" is on) is 0: no surface receives the decal.", id);
			}
			if (renderer == "gl_compatibility") {
				r_report.add(false, "RENDERER_UNSUPPORTED", "Decals don't render with the Compatibility renderer; use Forward+.", id);
			}
		}
		if (kind == "terrain_3d") {
			_check_terrain(r_report, raw, id);
			_check_bool(r_report, raw, "has_collision", id);
			_check_bool(r_report, raw, "cast_shadow", id);
			StudioScene3D::append_walk_solids(object, solids);
		}
		if (kind == "scatter_3d") {
			scattered += int(StudioFoliage::scatter_settings(object)["count"]);
			_check_scatter(r_report, raw, id, renderer, statuses);
		}
		if (kind == "player_spawn") {
			spawns.push_back(i);
		} else if (kind == "trigger_3d" && String(object.get("trigger_type", "")) == "exit") {
			exits.push_back(i);
		}
		if (kind == "prop_3d") {
			const Dictionary prop = StudioScene3D::object_prop(object);
			const String prop_id = object.get("prop_id", String());
			if (!prop.is_empty() && (StudioScene3D::has_inline_prop(object) || !checked_props.has(prop_id))) {
				_check_prop_assets(r_report, prop, id, statuses);
				if (StudioScene3D::has_inline_prop(object)) {
					_check_material_enums(r_report, _dict(object.get("prop", Variant())), id);
				}
				checked_props.insert(prop_id);
			}
			for (const Variant &value : _array(prop.get("lights", Variant()))) {
				const Dictionary light = _dict(value);
				shadow_lights += bool(light.get("shadow_enabled", false)) || bool(light.get("god_ray", false)) ? 1 : 0;
				local_lights++;
			}
		}
		if (kind == "prop_3d" || kind == "tile_3d") {
			const AABB local = StudioScene3D::object_local_bounds(object, scene);
			if (local.size != Vector3()) {
				Placed item;
				item.id = id;
				item.box = StudioScene3D::object_transform(object).xform(local);
				item.moves = StudioScene3D::object_moves(object);
				placed.push_back(item);
			}
			StudioScene3D::append_walk_solids(object, solids);
		}
	}
	if (shadow_lights > SHADOW_LIGHT_BUDGET) {
		r_report.add(false, "TOO_MANY_SHADOW_LIGHTS", vformat("%d lights cast shadows or rays (guideline: %d).", shadow_lights, SHADOW_LIGHT_BUDGET), String(), true);
	}
	if (local_lights > LOCAL_LIGHT_BUDGET) {
		r_report.add(false, "TOO_MANY_LIGHTS", vformat("%d omni and spot lights (guideline: %d).", local_lights, LOCAL_LIGHT_BUDGET), String(), true);
	}

	if (scattered > StudioFoliage::WARN_SCENE_COUNT) {
		r_report.add(false, "SCATTER_SCENE_BUDGET", vformat("%d scattered instances in this area (guideline: %d).", scattered, StudioFoliage::WARN_SCENE_COUNT), String(), true);
	}
	if (decals > 64) {
		r_report.add(false, "TOO_MANY_DECALS", vformat("%d decals (guideline: 64).", decals), String(), true);
	}
	if (probes > 4) {
		r_report.add(false, "TOO_MANY_PROBES", vformat("%d reflection probes (guideline: 4).", probes), String(), true);
	}

	_check_terrain_area(r_report, objects);
	_check_placement(r_report, placed, floor_height, solids);

	_check_traversal(r_report, p_raw, scene, p_map, solids);

	// Walkability: the spawn and each exit against the bounds.
	for (int index : spawns) {
		const Dictionary object = objects[index];
		const String id = object.get("id", String());
		const Vector3 feet = StudioScene3D::lift_to_terrain(solids, StudioScene3D::get_vec3(object, "position"));
		if (StudioScene3D::probe_walk(solids, feet, floor_height).blocked) {
			r_report.add(true, "SPAWN_BLOCKED", "Solid geometry intersects the Player Spawn.", id);
		}
		if (use_bounds && (feet.x < bounds_min.x || feet.x > bounds_max.x || feet.z < bounds_min.z || feet.z > bounds_max.z)) {
			r_report.add(true, "SPAWN_OUT_OF_BOUNDS", "The Player Spawn is outside the walk bounds.", id);
		}
	}
	for (int index : exits) {
		const Dictionary object = objects[index];
		const String id = object.get("id", String());
		const Vector3 at = StudioScene3D::get_vec3(object, "position");
		const Vector3 half = StudioScene3D::get_vec3(object, "size", Vector3(1, 2, 1)) * 0.5;
		if (use_bounds && (at.x + half.x < bounds_min.x || at.x - half.x > bounds_max.x || at.z + half.z < bounds_min.z || at.z - half.z > bounds_max.z)) {
			r_report.add(false, "EXIT_UNREACHABLE", "This exit lies wholly outside the walk bounds.", id, true);
		}
	}
}

} // namespace

Dictionary StudioAI::validate_area(const Dictionary &p_args, const String &p_folder) {
	const String target = p_args.get("target", String());
	if (target.is_empty()) {
		return _fail("\"target\" is required: an area ID or its res:// path.");
	}
	const String path = target.begins_with("res://") ? target.simplify_path() : p_folder.path_join(target + ".json");
	if (!p_folder.is_empty() && !path.begins_with(p_folder + "/")) {
		return _fail(vformat("%s isn't in %s.", path, p_folder));
	}
	if (!FileAccess::exists(path)) {
		return _fail(vformat("%s doesn't exist.", path));
	}
	Report report;
	report.path = path;
	report.verify_checksums = p_args.get("verify_checksums", false);
	Dictionary data;
	if (_read(report, path, data)) {
		const bool three_d = StudioScene3D::is_3d(data);
		for (const Variant &value : StudioProblemChecker::scan_area(path)) {
			const Dictionary problem = value;
			report.add(String(problem["severity"]) == "error", "PROBLEM_CHECKER", problem["message"], problem.get("entity_id", String()));
		}
		if (three_d) {
			_check_3d_area(report, data, path.begins_with("res://maps/"));
		}
		// 2D areas get the Problem Checker's link and file checks only.
	}
	return report.result(path);
}

Dictionary StudioAI::validate_prop(const Dictionary &p_args) {
	const String target = p_args.get("target", String());
	if (target.is_empty()) {
		return _fail("\"target\" is required: a prop ID or its res:// path.");
	}
	const String path = target.begins_with("res://") ? target.simplify_path() : StudioPropBuilder::resolve_prop_id(target);
	if (!path.begins_with("res://props/") || !FileAccess::exists(path)) {
		return _fail(vformat("No prop \"%s\" in res://props.", target));
	}
	Report report;
	report.path = path;
	Dictionary data;
	if (path.get_extension().to_lower() != "json" || !_read(report, path, data)) {
		return report.result(path);
	}
	const Dictionary prop = StudioPropBuilder::normalize(data);
	if (prop.is_empty()) {
		report.add(true, "INVALID_PROP", "A prop needs a \"parts\" array or a \"model_path\".");
		return report.result(path);
	}
	_unknown_fields(report, data, prop, "studio_requires,lights,model_path,node_path,base_scale,collision_mode,collision_size,collision_offset,tint,model_aabb,physics_mode,mass,friction,bounce,gravity_scale,push_impulse", String(), "The prop");
	const Array parts = _array(data.get("parts", Variant()));
	PackedStringArray names;
	for (int i = 0; i < parts.size(); i++) {
		const Dictionary part = _dict(parts[i]);
		const String name = part.get("name", String());
		if (!name.is_empty() && names.has(name)) {
			report.add(false, "DUPLICATE_PART_NAME", vformat("Two parts are called \"%s\".", name), name);
		}
		names.push_back(name);
		if (!StudioPropBuilder::get_shapes().has(String(part.get("shape", "")))) {
			report.add(true, "UNKNOWN_SHAPE", vformat("Part %d has an unknown shape.", i + 1), name);
		}
		_check_vector(report, part, "position", name);
		_check_vector(report, part, "rotation_deg", name);
		_check_vector(report, part, "scale", name);
	}
	_check_material_enums(report, data, String());
	_check_interchange(report, data);
	HashMap<String, String> statuses;
	_check_prop_assets(report, prop, String(), statuses);
	const String node_path = prop.get("node_path", String());
	if (StudioPropBuilder::is_model_prop(prop) && !node_path.is_empty() && !StudioPropBuilder::model_has_node(prop["model_path"], node_path)) {
		report.add(true, "MISSING_NODE", vformat("node_path \"%s\" isn't inside the model.", node_path));
	}
	return report.result(path);
}
