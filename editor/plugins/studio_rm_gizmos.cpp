/**************************************************************************/
/*  studio_rm_gizmos.cpp                                                  */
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

// rm-studio branch only (Reality's Mirage). Never port this file to main, which stays game-agnostic.

#include "studio_rm_gizmos.h"

#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "core/string/translation.h"
#include "core/templates/hash_map.h"
#include "editor/plugins/studio_rm_events.h"
#include "editor/plugins/studio_scene3d_builder.h"
#include "editor/themes/editor_scale.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/gui/button.h"
#include "scene/gui/label.h"
#include "scene/gui/option_button.h"
#include "scene/resources/immediate_mesh.h"
#include "scene/resources/material.h"
#include "scene/scene_string_names.h"

static constexpr const char *RMG_SURVIVAL_PATH = "res://data/rm_survival_config.json";
static constexpr const char *RMG_ACTIONS_PATH = "res://data/rm_actions.json";
static constexpr const char *RMG_TRIO_PATH = "res://data/rm_trio_config.json";
static constexpr const char *RMG_EVENT_DIR = "res://events";
// Kept in step with studio_rm_events.cpp's enum lists and game_runner.gd's _exec_rm_command().
static constexpr const char *RMG_CAMPFIRE_MODES = "ignite|tend|extinguish";
static constexpr const char *RMG_TRIO_ACTIONS = "cart_hitch|cart_park|cart_unblock|sora_carry|sora_board_cart|sora_place|spot_set|spot_clear";
static constexpr float RMG_LIFT = 0.02; // Rings sit just above the ground they mark.
static constexpr int RMG_SEGMENTS = 48;
static constexpr float RMG_CART_RADIUS = 1.2;

// ---------------------------------------------------------------------------------------------------------
// Data (read-only here: Database > RM Systems owns writing). Re-read only when a file's modified time
// changes, so redrawing on every gizmo drag stays cheap.

struct RmgCachedJson {
	uint64_t modified = 0;
	Dictionary data;
};

static HashMap<String, RmgCachedJson> &_rmg_cache() {
	static HashMap<String, RmgCachedJson> cache;
	return cache;
}

static Dictionary _rmg_read(const String &p_path) {
	if (!FileAccess::exists(p_path)) {
		_rmg_cache().erase(p_path);
		return Dictionary();
	}
	const uint64_t modified = FileAccess::get_modified_time(p_path);
	RmgCachedJson *cached = _rmg_cache().getptr(p_path);
	if (cached && cached->modified == modified) {
		return cached->data;
	}
	const Variant parsed = JSON::parse_string(FileAccess::get_file_as_string(p_path));
	RmgCachedJson entry;
	entry.modified = modified;
	entry.data = parsed.get_type() == Variant::DICTIONARY ? Dictionary(parsed) : Dictionary();
	_rmg_cache().insert(p_path, entry);
	return entry.data;
}

static String _rmg_str(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, Variant());
	return value.get_type() == Variant::STRING ? String(value) : String();
}

static Dictionary _rmg_dict(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, Variant());
	return value.get_type() == Variant::DICTIONARY ? Dictionary(value) : Dictionary();
}

static String _rmg_first_key(const Dictionary &p_table) {
	const Array keys = p_table.keys(); // File order.
	return keys.is_empty() ? String() : String(keys[0]);
}

static float _rmg_float(const Dictionary &p_dict, const String &p_key, float p_default) {
	const Variant value = p_dict.get(p_key, Variant());
	return value.get_type() == Variant::INT || value.get_type() == Variant::FLOAT ? float(value) : p_default;
}

// ---------------------------------------------------------------------------------------------------------
// Commands.

bool StudioRmGizmos::is_inline_command(const String &p_cmd) {
	return p_cmd == "rm_set_zone" || p_cmd == "rm_run_action" || p_cmd == "rm_campfire" || p_cmd == "rm_trio_action" || p_cmd == "rm_minigame" || p_cmd == "rm_command";
}

// An RM command string as its inline command, like game_runner.gd's _trigger_rm_command().
static Dictionary _rmg_from_string(const String &p_text) {
	Dictionary command;
	const String text = p_text.strip_edges();
	if (text.begins_with("rm_minigame:")) {
		command["cmd"] = "rm_minigame";
		command["minigame_id"] = text;
	} else if (StudioRmEvents::is_rm_command_string(text)) {
		command["cmd"] = "rm_command";
		command["command"] = text;
	}
	return command;
}

Dictionary StudioRmGizmos::inline_command(const Dictionary &p_object) {
	const Variant value = p_object.get("rm_cmd", Variant());
	if (value.get_type() == Variant::STRING) {
		return _rmg_from_string(value);
	}
	const Dictionary command = _rmg_dict(p_object, "rm_cmd");
	return is_inline_command(_rmg_str(command, "cmd")) ? command : Dictionary();
}

void StudioRmGizmos::split_minigame(const String &p_id, String &r_kind, String &r_param) {
	const String id = p_id.strip_edges().trim_prefix("rm_minigame:");
	const int colon = id.find(":");
	r_kind = colon < 0 ? id : id.substr(0, colon);
	r_param = colon < 0 ? String() : id.substr(colon + 1);
}

// rm_explore:zone:<id>, rm_explore:campfire:<mode>, rm_explore:action|rest:<id>, rm_trio:spot:set:<tag> and
// rm_trio:<cart|sora|spot>:<verb> (the Gen Event stubs) as the matching inline command.
static Dictionary _rmg_from_minigame(const String &p_id) {
	Dictionary command;
	const Vector<String> parts = p_id.strip_edges().split(":");
	if (parts[0] == "rm_minigame") {
		return _rmg_from_string(p_id);
	}
	if (parts.size() >= 3 && parts[0] == "rm_explore") {
		const String rest = p_id.strip_edges().substr(parts[0].length() + parts[1].length() + 2);
		if (parts[1] == "zone") {
			command["cmd"] = "rm_set_zone";
			command["zone_id"] = rest;
		} else if (parts[1] == "campfire" && String(RMG_CAMPFIRE_MODES).split("|").has(rest)) {
			command["cmd"] = "rm_campfire";
			command["mode"] = rest;
		} else if (parts[1] == "action" || parts[1] == "rest") {
			command["cmd"] = "rm_run_action";
			command["action_id"] = rest;
		}
	} else if (parts.size() >= 3 && parts[0] == "rm_trio") {
		const String action = parts[1] + "_" + parts[2];
		if (action == "spot_set" && parts.size() >= 4) {
			command["cmd"] = "rm_trio_action";
			command["action"] = "spot_set";
			command["spot_tag"] = parts[3];
		} else if (parts.size() == 3 && String(RMG_TRIO_ACTIONS).split("|").has(action) && action != "spot_set") {
			command["cmd"] = "rm_trio_action";
			command["action"] = action;
		}
	}
	return command;
}

Dictionary StudioRmGizmos::command_from_event(const String &p_event_id) {
	if (p_event_id.is_empty()) {
		return Dictionary();
	}
	const Dictionary event = _rmg_read(String(RMG_EVENT_DIR).path_join(p_event_id + ".json"));
	const Variant commands_value = event.get("commands", Variant());
	if (commands_value.get_type() != Variant::ARRAY) {
		return Dictionary();
	}
	const Array commands = commands_value;
	// Only an event that is just this one command (blank rows and comments aside) converts.
	Dictionary found;
	for (int i = 0; i < commands.size(); i++) {
		if (commands[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary row = commands[i];
		const String cmd = _rmg_str(row, "cmd");
		if (cmd.is_empty() || cmd == "comment") {
			continue;
		}
		if (!found.is_empty()) {
			return Dictionary();
		}
		if (is_inline_command(cmd)) {
			found = row.duplicate(true);
		} else if (cmd == "minigame") {
			found = _rmg_from_minigame(_rmg_str(row, "minigame_id"));
			if (found.is_empty()) {
				found = _rmg_from_string(_rmg_str(row, "minigame_id")); // Any other RM command string.
			}
		}
		if (found.is_empty()) {
			return Dictionary();
		}
	}
	return found;
}

Dictionary StudioRmGizmos::classify(const Dictionary &p_object) {
	Dictionary command = inline_command(p_object);
	if (command.is_empty()) {
		command = command_from_event(_rmg_str(p_object, "event_id"));
	}
	Dictionary result;
	String role;
	String id;
	const String cmd = _rmg_str(command, "cmd");
	if (cmd == "rm_set_zone") {
		role = "zone";
		id = _rmg_str(command, "zone_id");
	} else if (cmd == "rm_trio_action" && _rmg_str(command, "action") == "spot_set") {
		role = "spot";
		id = _rmg_str(command, "spot_tag");
	} else if (cmd == "rm_campfire") {
		role = "campfire";
		id = _rmg_str(command, "mode");
	} else if (cmd == "rm_run_action") {
		id = _rmg_str(command, "action_id");
		const Dictionary actions = _rmg_read(RMG_ACTIONS_PATH);
		role = _rmg_dict(actions, "rests").has(id) && !_rmg_dict(actions, "actions").has(id) ? "campfire" : "action";
	} else if (cmd == "rm_minigame") {
		role = "minigame";
		String param;
		split_minigame(_rmg_str(command, "minigame_id"), id, param);
	}
	result["role"] = role;
	result["id"] = id;
	return result;
}

Dictionary StudioRmGizmos::default_command(const String &p_cmd) {
	Dictionary command;
	command["cmd"] = p_cmd;
	if (p_cmd == "rm_set_zone") {
		command["zone_id"] = _rmg_first_key(_rmg_dict(_rmg_read(RMG_SURVIVAL_PATH), "zones"));
	} else if (p_cmd == "rm_run_action") {
		const Dictionary actions = _rmg_read(RMG_ACTIONS_PATH);
		String id = _rmg_first_key(_rmg_dict(actions, "actions"));
		if (id.is_empty()) {
			id = _rmg_first_key(_rmg_dict(actions, "rests"));
		}
		command["action_id"] = id;
	} else if (p_cmd == "rm_campfire") {
		command["mode"] = "ignite";
	} else if (p_cmd == "rm_trio_action") {
		command["action"] = "spot_set";
		command["spot_tag"] = _rmg_first_key(_rmg_dict(_rmg_read(RMG_TRIO_PATH), "safe_spots"));
	} else if (p_cmd == "rm_minigame") {
		command["minigame_id"] = "rm_minigame:firecraft";
	} else if (p_cmd == "rm_command") {
		command["command"] = "rm_cabin:open";
	}
	return command;
}

// ---------------------------------------------------------------------------------------------------------
// + Add RM Trigger presets.

String StudioRmGizmos::preset_label(int p_preset) {
	switch (p_preset) {
		case PRESET_ZONE:
			return TTR("Temperature Zone");
		case PRESET_SAFE_SPOT:
			return TTR("Safe Spot");
		case PRESET_CAMPFIRE:
			return TTR("Campfire / Rest");
		case PRESET_RESOURCE:
			return TTR("Resource / Landmark");
		case PRESET_MINIGAME:
			return TTR("RM Minigame");
	}
	return String();
}

bool StudioRmGizmos::preset_available(int p_preset) {
	return !preset(p_preset).is_empty();
}

Dictionary StudioRmGizmos::preset(int p_preset) {
	Dictionary command;
	String activation = "touch";
	bool once = false;
	String name;
	switch (p_preset) {
		case PRESET_ZONE: {
			command = default_command("rm_set_zone");
			name = "RM Zone: " + _rmg_str(command, "zone_id");
		} break;
		case PRESET_SAFE_SPOT: {
			command = default_command("rm_trio_action");
			name = "RM Safe Spot: " + _rmg_str(command, "spot_tag");
		} break;
		case PRESET_CAMPFIRE: {
			activation = "action";
			if (!_rmg_dict(_rmg_read(RMG_SURVIVAL_PATH), "campfire").is_empty()) {
				command = default_command("rm_campfire");
				name = "RM Campfire";
			} else {
				command["cmd"] = "rm_run_action";
				command["action_id"] = _rmg_first_key(_rmg_dict(_rmg_read(RMG_ACTIONS_PATH), "rests"));
				name = "RM Rest: " + _rmg_str(command, "action_id");
			}
		} break;
		case PRESET_RESOURCE: {
			activation = "action";
			once = true;
			command["cmd"] = "rm_run_action";
			command["action_id"] = _rmg_first_key(_rmg_dict(_rmg_read(RMG_ACTIONS_PATH), "actions"));
			name = "RM Action: " + _rmg_str(command, "action_id");
		} break;
		case PRESET_MINIGAME: {
			activation = "action";
			command = default_command("rm_minigame");
			name = "RM Minigame: firecraft";
		} break;
		default:
			return Dictionary();
	}
	// No id to point at (an empty table): nothing sensible to pre-fill.
	const Array keys = command.keys();
	for (int i = 0; i < keys.size(); i++) {
		if (String(keys[i]) != "cmd" && String(command[keys[i]]).is_empty()) {
			return Dictionary();
		}
	}
	Dictionary keys_out;
	keys_out["name"] = name;
	keys_out["trigger_type"] = "event";
	keys_out["activation"] = activation;
	keys_out["once"] = once;
	keys_out["rm_cmd"] = command;
	if (p_preset == PRESET_ZONE) {
		// A zone covers ground: 4 x 2 x 4 m to start with (other presets keep the 1 x 2 x 1 default).
		Array size;
		size.push_back(4);
		size.push_back(2);
		size.push_back(4);
		keys_out["size"] = size;
	}
	return keys_out;
}

Color StudioRmGizmos::zone_color(const String &p_zone_id) {
	if (p_zone_id == "warm") {
		return Color(1.0, 0.68, 0.2); // Amber.
	}
	if (p_zone_id == "sheltered") {
		return Color(0.35, 0.9, 0.45); // Green.
	}
	if (p_zone_id == "exposed") {
		return Color(0.55, 0.85, 1.0); // Ice blue.
	}
	if (p_zone_id == "windstorm") {
		return Color(0.7, 0.45, 1.0); // Violet.
	}
	if (!_rmg_dict(_rmg_read(RMG_SURVIVAL_PATH), "zones").has(p_zone_id)) {
		return Color(1.0, 0.25, 0.25); // Not in rm_survival_config.json.
	}
	return Color(0.85, 0.85, 0.85); // A zone of the project's own.
}

// ---------------------------------------------------------------------------------------------------------
// Overlays.

static void _rmg_line(Ref<ImmediateMesh> &p_mesh, const Vector3 &p_a, const Vector3 &p_b, const Color &p_color) {
	p_mesh->surface_set_color(p_color);
	p_mesh->surface_add_vertex(p_a);
	p_mesh->surface_set_color(p_color);
	p_mesh->surface_add_vertex(p_b);
}

// An ellipse in p_xf's local XZ plane at height p_y (a circle when the radii match).
static void _rmg_ring(Ref<ImmediateMesh> &p_mesh, const Transform3D &p_xf, float p_y, float p_rx, float p_rz, const Color &p_color, bool p_dashed = false) {
	Vector3 previous = p_xf.xform(Vector3(p_rx, p_y, 0));
	for (int i = 1; i <= RMG_SEGMENTS; i++) {
		const float angle = Math::TAU * i / RMG_SEGMENTS;
		const Vector3 point = p_xf.xform(Vector3(Math::cos(angle) * p_rx, p_y, Math::sin(angle) * p_rz));
		if (!p_dashed || (i % 2) == 0) {
			_rmg_line(p_mesh, previous, point, p_color);
		}
		previous = point;
	}
}

static void _rmg_box(Ref<ImmediateMesh> &p_mesh, const Transform3D &p_xf, const AABB &p_box, const Color &p_color) {
	for (int i = 0; i < 8; i++) {
		for (int bit = 1; bit <= 4; bit <<= 1) {
			const int j = i ^ bit;
			if (j > i) {
				_rmg_line(p_mesh, p_xf.xform(p_box.get_endpoint(i)), p_xf.xform(p_box.get_endpoint(j)), p_color);
			}
		}
	}
}

// Position and yaw only, so rings stay flat and round whatever the object's scale or tilt.
static Transform3D _rmg_ground(const Dictionary &p_object) {
	const Transform3D xf = StudioScene3D::object_transform(p_object);
	const Vector3 forward = xf.basis.get_column(2);
	const float yaw = Math::atan2(forward.x, forward.z);
	return Transform3D(Basis(Vector3(0, 1, 0), yaw), xf.origin);
}

void StudioRmGizmos::attach(Node3D *p_overlay_root) {
	if (mesh || !p_overlay_root) {
		return;
	}
	mesh = memnew(MeshInstance3D);
	mesh->set_name("RmOverlays");
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	material->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	material->set_render_priority(90); // Under the selection outline (100).
	mesh->set_material_override(material);
	mesh->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	p_overlay_root->add_child(mesh);
}

void StudioRmGizmos::set_enabled(bool p_enabled) {
	enabled = p_enabled;
	if (!enabled) {
		clear();
	}
}

void StudioRmGizmos::clear() {
	if (mesh) {
		mesh->set_mesh(Ref<Mesh>());
	}
}

void StudioRmGizmos::update(const Dictionary &p_scene) {
	if (!mesh) {
		return;
	}
	if (!enabled || p_scene.is_empty()) {
		clear();
		return;
	}
	const Dictionary trio = _rmg_read(RMG_TRIO_PATH);
	const Dictionary comfort = _rmg_dict(trio, "comfort");
	const String sora_id = _rmg_str(_rmg_dict(trio, "carry"), "sora_character_id");
	const String cart_id = _rmg_str(_rmg_dict(trio, "cart"), "cart_object_id");
	const float comfort_radius = MAX(0.1f, _rmg_float(comfort, "base_comfort_radius_m", 4.0));
	const float max_radius = comfort_radius + _rmg_float(comfort, "radius_per_comfort_lv_m", 0.0) * _rmg_float(comfort, "max_comfort_lv", 0.0);

	Ref<ImmediateMesh> lines;
	lines.instantiate();
	bool any = false;
	// ImmediateMesh refuses an empty surface: open it on the first overlay.
	auto begin = [&]() {
		if (!any) {
			lines->surface_begin(Mesh::PRIMITIVE_LINES);
			any = true;
		}
	};
	const Variant objects_value = p_scene.get("objects", Variant());
	const Array objects = objects_value.get_type() == Variant::ARRAY ? Array(objects_value) : Array();
	for (int i = 0; i < objects.size(); i++) {
		if (objects[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary object = objects[i];
		const String kind = _rmg_str(object, "kind");
		if (kind == "npc" && !sora_id.is_empty() && _rmg_str(object, "character_id") == sora_id) {
			// Sora's comfort ring: the base radius, and the most a full comfort level reaches (dashed).
			begin();
			const Transform3D ground = _rmg_ground(object);
			_rmg_ring(lines, ground, RMG_LIFT, comfort_radius, comfort_radius, Color(1.0, 0.55, 0.75, 0.9));
			if (max_radius > comfort_radius + 0.01) {
				_rmg_ring(lines, ground, RMG_LIFT, max_radius, max_radius, Color(1.0, 0.55, 0.75, 0.35), true);
			}
		} else if ((kind == "prop_3d" || kind == "sprite_2d") && !cart_id.is_empty() && _rmg_str(object, "id") == cart_id) {
			// The pushcart: a status ring under it.
			begin();
			const Transform3D ground = _rmg_ground(object);
			const Vector3 scale = StudioScene3D::get_vec3(object, "scale", Vector3(1, 1, 1));
			const float radius = RMG_CART_RADIUS * MAX(0.25f, MAX(Math::abs(scale.x), Math::abs(scale.z)));
			_rmg_ring(lines, ground, RMG_LIFT, radius, radius, Color(0.85, 0.65, 0.4));
			_rmg_ring(lines, ground, RMG_LIFT, radius * 0.85, radius * 0.85, Color(0.85, 0.65, 0.4, 0.5));
		} else if (kind == "trigger_3d") {
			const Dictionary info = classify(object);
			const String role = info["role"];
			if (role.is_empty() || role == "action") {
				continue; // Plain actions keep the trigger's own wireframe.
			}
			begin();
			const Vector3 size = StudioScene3D::get_vec3(object, "size", Vector3(1, 2, 1)).maxf(0.05);
			const Transform3D xf = StudioScene3D::object_transform(object);
			const float floor_y = -size.y * 0.5 + RMG_LIFT;
			if (role == "zone") {
				// The box redrawn a hair larger in the zone's colour, plus a floor cross so it reads from above.
				const Color color = zone_color(info["id"]);
				const Vector3 grown = size * 1.01;
				_rmg_box(lines, xf, AABB(-grown * 0.5, grown), color);
				_rmg_line(lines, xf.xform(Vector3(-size.x * 0.5, floor_y, -size.z * 0.5)), xf.xform(Vector3(size.x * 0.5, floor_y, size.z * 0.5)), Color(color, 0.5));
				_rmg_line(lines, xf.xform(Vector3(size.x * 0.5, floor_y, -size.z * 0.5)), xf.xform(Vector3(-size.x * 0.5, floor_y, size.z * 0.5)), Color(color, 0.5));
			} else if (role == "spot") {
				// Safe spot: a double ring filling the footprint.
				const Color color(0.55, 1.0, 0.9);
				_rmg_ring(lines, xf, floor_y, size.x * 0.45, size.z * 0.45, color);
				_rmg_ring(lines, xf, floor_y, size.x * 0.3, size.z * 0.3, Color(color, 0.6));
			} else if (role == "campfire") {
				_rmg_ring(lines, xf, floor_y, size.x * 0.4, size.z * 0.4, Color(1.0, 0.45, 0.15), true);
			} else if (role == "minigame") {
				// Minigame: a target (outer ring, inner ring, four ticks pointing in), tinted per kind.
				const String kind = info["id"];
				const Color color = kind == "forage" ? Color(0.6, 0.95, 0.3) : (kind == "spearfish" ? Color(0.3, 0.7, 1.0) : (kind == "hunt" ? Color(0.95, 0.35, 0.35) : Color(1.0, 0.82, 0.2)));
				const float rx = size.x * 0.42;
				const float rz = size.z * 0.42;
				_rmg_ring(lines, xf, floor_y, rx, rz, color);
				_rmg_ring(lines, xf, floor_y, rx * 0.25, rz * 0.25, color);
				for (int t = 0; t < 4; t++) {
					const float angle = Math::TAU * t / 4.0 + Math::PI * 0.25;
					const Vector3 dir(Math::cos(angle), 0, Math::sin(angle));
					_rmg_line(lines, xf.xform(Vector3(dir.x * rx, floor_y, dir.z * rz)), xf.xform(Vector3(dir.x * rx * 0.55, floor_y, dir.z * rz * 0.55)), color);
				}
			}
		}
	}
	if (any) {
		lines->surface_end();
	}
	mesh->set_mesh(any ? Ref<Mesh>(lines) : Ref<Mesh>());
}

// ---------------------------------------------------------------------------------------------------------
// Inspector panel.

static constexpr int RMG_COMMAND_COUNT = 6;
static const char *RMG_COMMANDS[RMG_COMMAND_COUNT] = { "rm_set_zone", "rm_run_action", "rm_campfire", "rm_trio_action", "rm_minigame", "rm_command" };

void StudioRmTriggerPanel::_fill_option(OptionButton *p_option, const PackedStringArray &p_ids, const String &p_current) {
	p_option->clear();
	int selected = -1;
	for (int i = 0; i < p_ids.size(); i++) {
		p_option->add_item(p_ids[i]);
		p_option->set_item_metadata(i, p_ids[i]);
		if (p_ids[i] == p_current) {
			selected = i;
		}
	}
	if (selected < 0 && !p_current.is_empty()) {
		// Kept as it is: an id the data no longer has.
		p_option->add_item(vformat(TTR("%s (missing)"), p_current));
		selected = p_option->get_item_count() - 1;
		p_option->set_item_metadata(selected, p_current);
	}
	if (selected >= 0) {
		p_option->select(selected);
	}
}

String StudioRmTriggerPanel::_option_id(OptionButton *p_option) {
	return p_option->get_selected() < 0 ? String() : String(p_option->get_selected_metadata());
}

void StudioRmTriggerPanel::_emit(const Dictionary &p_command, bool p_clear_event_id) {
	if (change_callback.is_valid()) {
		change_callback.call(p_command, p_clear_event_id);
	}
}

void StudioRmTriggerPanel::_convert_pressed() {
	const Dictionary from_event = StudioRmGizmos::command_from_event(_rmg_str(trigger, "event_id"));
	if (!from_event.is_empty()) {
		_emit(from_event, true); // The stub's one command moves onto the trigger; the event file stays.
	} else {
		_emit(StudioRmGizmos::default_command("rm_set_zone"), false);
	}
}

void StudioRmTriggerPanel::_remove_pressed() {
	_emit(Dictionary(), false);
}

void StudioRmTriggerPanel::_command_selected(int p_index) {
	if (p_index < 0 || p_index >= RMG_COMMAND_COUNT) {
		return;
	}
	_emit(StudioRmGizmos::default_command(RMG_COMMANDS[p_index]), false);
}

void StudioRmTriggerPanel::_value_selected(int p_index) {
	Dictionary next = command.duplicate(true);
	const String cmd = _rmg_str(command, "cmd");
	const String id = _option_id(value_option);
	if (cmd == "rm_set_zone") {
		next["zone_id"] = id;
	} else if (cmd == "rm_run_action") {
		next["action_id"] = id;
	} else if (cmd == "rm_campfire") {
		next["mode"] = id;
	} else if (cmd == "rm_trio_action") {
		next["action"] = id;
		if (id == "spot_set") {
			if (_rmg_str(next, "spot_tag").is_empty()) {
				next["spot_tag"] = _rmg_first_key(_rmg_dict(_rmg_read(RMG_TRIO_PATH), "safe_spots"));
			}
		} else {
			next.erase("spot_tag");
		}
	} else if (cmd == "rm_minigame") {
		// forage keeps a subtype (the first, when it had none); the others take no parameter.
		String kind;
		String param;
		StudioRmGizmos::split_minigame(_rmg_str(command, "minigame_id"), kind, param);
		if (id == "forage") {
			const PackedStringArray kinds = StudioRmEvents::list_ids("forage_kinds");
			if (kind != "forage" || param.is_empty()) {
				param = kinds.is_empty() ? String() : kinds[0];
			}
			next["minigame_id"] = "rm_minigame:forage" + (param.is_empty() ? String() : ":" + param);
		} else {
			next["minigame_id"] = "rm_minigame:" + id;
		}
	}
	_emit(next, false);
}

void StudioRmTriggerPanel::_spot_selected(int p_index) {
	Dictionary next = command.duplicate(true);
	if (_rmg_str(command, "cmd") == "rm_minigame") {
		next["minigame_id"] = "rm_minigame:forage:" + _option_id(spot_option);
	} else {
		next["spot_tag"] = _option_id(spot_option);
	}
	_emit(next, false);
}

void StudioRmTriggerPanel::set_trigger(const Dictionary &p_trigger, bool p_locked) {
	trigger = p_trigger;
	command = StudioRmGizmos::inline_command(p_trigger);
	const bool inline_rm = !command.is_empty();
	const String event_id = _rmg_str(p_trigger, "event_id");

	convert_button->set_visible(!inline_rm);
	convert_button->set_disabled(p_locked);
	const bool from_stub = !inline_rm && !StudioRmGizmos::command_from_event(event_id).is_empty();
	convert_button->set_tooltip_text(from_stub
					? vformat(TTR("Move the RM command of event %s onto this trigger and clear its Event. The event file stays."), event_id)
					: TTR("Give this trigger its own RM command (a Set Zone to start with), edited here without an event file."));
	command_row->set_visible(inline_rm);
	value_row->set_visible(inline_rm);
	remove_button->set_visible(inline_rm);
	remove_button->set_disabled(p_locked);
	spot_row->set_visible(false);
	spot_label->set_text(TTR("Spot"));
	if (!inline_rm) {
		summary->set_text(from_stub ? vformat(TTR("Event %s is a single RM command."), event_id) : TTR("No inline RM command."));
		return;
	}

	const String cmd = _rmg_str(command, "cmd");
	summary->set_text(TTR("Runs when the trigger fires") + (event_id.is_empty() ? String() : vformat(TTR(", before event %s"), event_id)) + ":\n" + cmd + StudioRmEvents::describe(command));
	for (int i = 0; i < RMG_COMMAND_COUNT; i++) {
		if (cmd == RMG_COMMANDS[i]) {
			command_option->select(i);
		}
	}
	value_row->set_visible(cmd != "rm_command"); // A typed command string: shown in the summary only.
	command_option->set_disabled(p_locked);
	value_option->set_disabled(p_locked);
	spot_option->set_disabled(p_locked);
	if (cmd == "rm_set_zone") {
		value_label->set_text(TTR("Zone"));
		_fill_option(value_option, StudioRmEvents::list_ids("zones"), _rmg_str(command, "zone_id"));
	} else if (cmd == "rm_run_action") {
		value_label->set_text(TTR("Action"));
		_fill_option(value_option, StudioRmEvents::list_ids("actions"), _rmg_str(command, "action_id"));
	} else if (cmd == "rm_campfire") {
		value_label->set_text(TTR("Mode"));
		_fill_option(value_option, String(RMG_CAMPFIRE_MODES).split("|"), _rmg_str(command, "mode"));
	} else if (cmd == "rm_trio_action") {
		value_label->set_text(TTR("Trio"));
		const String action = _rmg_str(command, "action");
		_fill_option(value_option, String(RMG_TRIO_ACTIONS).split("|"), action);
		if (action == "spot_set") {
			spot_row->set_visible(true);
			_fill_option(spot_option, StudioRmEvents::list_ids("safe_spots"), _rmg_str(command, "spot_tag"));
		}
	} else if (cmd == "rm_minigame") {
		value_label->set_text(TTR("Minigame"));
		String kind;
		String param;
		StudioRmGizmos::split_minigame(_rmg_str(command, "minigame_id"), kind, param);
		_fill_option(value_option, StudioRmEvents::list_ids("minigame_kinds"), kind);
		if (kind == "forage") {
			spot_row->set_visible(true);
			spot_label->set_text(TTR("Forage"));
			_fill_option(spot_option, StudioRmEvents::list_ids("forage_kinds"), param);
		}
	}
}

static HBoxContainer *_rmg_row(Control *p_parent, const String &p_label, OptionButton *&r_option, Label **r_label = nullptr) {
	HBoxContainer *row = memnew(HBoxContainer);
	Label *label = memnew(Label(p_label));
	label->set_custom_minimum_size(Size2(64, 0) * EDSCALE);
	row->add_child(label);
	r_option = memnew(OptionButton);
	r_option->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	r_option->set_clip_text(true);
	row->add_child(r_option);
	p_parent->add_child(row);
	if (r_label) {
		*r_label = label;
	}
	return row;
}

StudioRmTriggerPanel::StudioRmTriggerPanel() {
	Label *heading = memnew(Label(TTR("Reality's Mirage")));
	heading->set_theme_type_variation("HeaderSmall");
	add_child(heading);
	summary = memnew(Label);
	summary->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	summary->set_modulate(Color(1, 1, 1, 0.75));
	add_child(summary);

	convert_button = memnew(Button(TTR("Convert to Inline RM Trigger")));
	convert_button->connect(SceneStringName(pressed), callable_mp(this, &StudioRmTriggerPanel::_convert_pressed));
	add_child(convert_button);

	command_row = _rmg_row(this, TTR("Command"), command_option);
	command_option->add_item(TTR("Set Zone"));
	command_option->add_item(TTR("Run Action / Rest"));
	command_option->add_item(TTR("Campfire"));
	command_option->add_item(TTR("Trio Action"));
	command_option->add_item(TTR("Minigame"));
	command_option->add_item(TTR("RM Command (typed)"));
	command_option->set_item_tooltip(5, TTR("An rm_cabin: / rm_explore: / rm_trio: / rm_cargo: / rm_craft: string, run through RMSurvival. Edit its text in the trigger's rm_cmd."));
	command_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioRmTriggerPanel::_command_selected));
	value_row = _rmg_row(this, TTR("Zone"), value_option, &value_label);
	value_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioRmTriggerPanel::_value_selected));
	spot_row = _rmg_row(this, TTR("Spot"), spot_option, &spot_label);
	spot_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioRmTriggerPanel::_spot_selected));

	remove_button = memnew(Button(TTR("Remove Inline RM Command")));
	remove_button->connect(SceneStringName(pressed), callable_mp(this, &StudioRmTriggerPanel::_remove_pressed));
	add_child(remove_button);
}
