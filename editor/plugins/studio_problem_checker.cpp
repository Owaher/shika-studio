/**************************************************************************/
/*  studio_problem_checker.cpp                                            */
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

#include "studio_problem_checker.h"

#include "editor/plugins/studio_prop_motion.h"
#include "editor/plugins/studio_scene3d_builder.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "editor/plugins/studio_database_page.h"
#include "editor/plugins/studio_dialogue_boxes.h"
#include "editor/plugins/studio_dialogue_editor.h"
#include "editor/plugins/studio_editor_plugin.h" // StudioDoors.
#include "editor/plugins/studio_camera_director.h" // BASE_MARKER.
#include "editor/plugins/studio_npc_generator.h" // StudioNpc::list_pools().
#include "editor/plugins/studio_prop_builder.h"
#include "editor/plugins/studio_rm_events.h" // rm-studio only.
#include "editor/plugins/studio_rm_gizmos.h" // rm-studio only: inline rm_cmd on trigger_3d.
#include "editor/plugins/studio_rm_systems.h" // rm-studio only: is_available().
#include "editor/plugins/studio_weather_3d.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/label.h"
#include "scene/gui/tab_container.h"
#include "scene/gui/tree.h"
#include "scene/resources/texture.h"

// Dialogue tags that aren't [Expression] changes (see STUDIO_SPEC.md, "Dialogue format decisions").
static int _pc_chapter_of(const String &p_id);

static constexpr const char *CONTROL_TAGS[] = { "UNSKIPPABLE", "AUTO", "THOUGHT", "FADE_OUT", "FADE_IN" };
static constexpr const char *CONTROL_PREFIXES[] = { "WAIT", "TEXT_SPEED", "SFX:", "MUSIC:", "CAMERA:" };

static String _pc_string(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, String());
	return value.get_type() == Variant::STRING ? String(value) : String();
}

static Array _pc_array(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, Array());
	return value.get_type() == Variant::ARRAY ? Array(value) : Array();
}

static Dictionary _pc_dict(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, Dictionary());
	return value.get_type() == Variant::DICTIONARY ? Dictionary(value) : Dictionary();
}

// False (with r_error set) when the file exists but isn't a readable JSON object.
static bool _pc_read(const String &p_path, Dictionary &r_data, String &r_error) {
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(FileAccess::get_file_as_string(p_path)) != OK) {
		r_error = vformat("line %d: %s", json->get_error_line(), json->get_error_message());
		return false;
	}
	if (json->get_data().get_type() != Variant::DICTIONARY) {
		r_error = "not a JSON object";
		return false;
	}
	r_data = json->get_data();
	return true;
}

static PackedStringArray _pc_files(const String &p_dir, const String &p_extension) {
	PackedStringArray paths;
	if (!DirAccess::dir_exists_absolute(p_dir)) {
		return paths;
	}
	PackedStringArray files = DirAccess::get_files_at(p_dir);
	files.sort();
	for (const String &file : files) {
		if (file.get_extension().to_lower() == p_extension) {
			paths.push_back(p_dir.path_join(file));
		}
	}
	return paths;
}

static bool _pc_missing(const String &p_path) {
	return !p_path.is_empty() && !FileAccess::exists(p_path) && !ResourceLoader::exists(p_path);
}

static void _pc_add(Array &r_problems, bool p_error, const String &p_message, const String &p_tab, const String &p_path, const Dictionary &p_where = Dictionary()) {
	Dictionary problem = p_where.duplicate();
	problem["severity"] = p_error ? "error" : "warning";
	problem["message"] = p_message;
	problem["tab"] = p_tab;
	problem["path"] = p_path;
	r_problems.push_back(problem);
}

static Dictionary _pc_entity(const String &p_kind_key, const String &p_id) {
	Dictionary where;
	where["kind_key"] = p_kind_key;
	where["entity_id"] = p_id;
	return where;
}

static Dictionary _pc_at(const String &p_key, int p_value) {
	Dictionary where;
	where[p_key] = p_value;
	return where;
}

// ---------------------------------------------------------------------------
// Milestone 3: 3D scenes and maps.

static Dictionary _pc_find_character(const Array &p_characters, const String &p_name);

static bool _pc_area_exists(const String &p_id) {
	return FileAccess::exists(String("res://scenes").path_join(p_id + ".json")) || FileAccess::exists(String("res://maps").path_join(p_id + ".json"));
}

// The Camera Angle Marker IDs of a 3D area.
static PackedStringArray _pc_marker_ids(const Dictionary &p_area) {
	PackedStringArray ids;
	const Array markers = _pc_array(_pc_dict(p_area, "camera"), "markers");
	for (int i = 0; i < markers.size(); i++) {
		if (markers[i].get_type() == Variant::DICTIONARY) {
			ids.push_back(_pc_string(markers[i], "id"));
		}
	}
	return ids;
}

// Every door_id on a 3D exit trigger, and every marker ID, across res://scenes and res://maps.
static void _pc_collect_3d(PackedStringArray &r_doors, PackedStringArray &r_markers) {
	const char *dirs[] = { "res://scenes", "res://maps" };
	for (const char *dir : dirs) {
		for (const String &path : _pc_files(dir, "json")) {
			Dictionary area;
			String error;
			if (!_pc_read(path, area, error) || !StudioScene3D::is_3d(area)) {
				continue;
			}
			const Array objects = _pc_array(area, "objects");
			for (int i = 0; i < objects.size(); i++) {
				const Dictionary object = objects[i].get_type() == Variant::DICTIONARY ? Dictionary(objects[i]) : Dictionary();
				if (_pc_string(object, "kind") == "trigger_3d" && !_pc_string(object, "door_id").is_empty()) {
					r_doors.push_back(_pc_string(object, "door_id"));
				}
			}
			r_markers.append_array(_pc_marker_ids(area));
		}
	}
}

static void _scan_area_3d(Array &r_problems, const Dictionary &p_data, const String &p_area, const String &p_tab, const String &p_path, const Array &p_characters, const Array &p_areas, const PackedStringArray &p_doors_3d, const PackedStringArray &p_switches, const PackedStringArray &p_pools) {
	const String movement = _pc_string(p_data, "movement");
	if (!movement.is_empty() && movement != "side" && movement != "free") {
		_pc_add(r_problems, false, vformat(TTR("%s: Movement \"%s\" isn't side or free; Play uses side."), p_area, movement), p_tab, p_path);
	}
	// Milestone 3 QoL: Sprite Sheet and Walk Speed.
	const String sprite_sheet = _pc_string(p_data, "sprite_sheet");
	if (!sprite_sheet.is_empty() && sprite_sheet != "auto" && sprite_sheet != "side" && sprite_sheet != "rpg") {
		_pc_add(r_problems, false, vformat(TTR("%s: Sprite Sheet \"%s\" isn't auto, side or rpg; Play uses auto."), p_area, sprite_sheet), p_tab, p_path);
	}
	const Variant walk_speed = p_data.get("walk_speed", Variant());
	if (walk_speed.get_type() != Variant::NIL && ((walk_speed.get_type() != Variant::INT && walk_speed.get_type() != Variant::FLOAT) || double(walk_speed) <= 0)) {
		_pc_add(r_problems, false, vformat(TTR("%s: Walk Speed isn't a positive number; Play uses 4.2 m/s."), p_area), p_tab, p_path);
	}
	// 3D elevation and weather.
	const Variant floor_height = p_data.get("floor_height", Variant());
	if (floor_height.get_type() != Variant::NIL && floor_height.get_type() != Variant::INT && floor_height.get_type() != Variant::FLOAT) {
		_pc_add(r_problems, false, vformat(TTR("%s: Floor Height isn't a number; Play uses 0."), p_area), p_tab, p_path);
	}
	const String weather_preset = _pc_string(p_data, "weather_preset");
	if (!weather_preset.is_empty() && !StudioWeather3D::is_preset(weather_preset)) {
		_pc_add(r_problems, false, vformat(TTR("%s: Weather \"%s\" isn't a preset; Play shows none."), p_area, weather_preset), p_tab, p_path);
	}
	const Variant weather_intensity = p_data.get("weather_intensity", Variant());
	if (weather_intensity.get_type() != Variant::NIL && ((weather_intensity.get_type() != Variant::INT && weather_intensity.get_type() != Variant::FLOAT) || double(weather_intensity) < 0 || double(weather_intensity) > 3)) {
		_pc_add(r_problems, false, vformat(TTR("%s: Weather Intensity isn't a number from 0 to 3."), p_area), p_tab, p_path);
	}
	const Array objects = _pc_array(p_data, "objects");
	PackedStringArray all_ids; // For attach_to.
	for (int i = 0; i < objects.size(); i++) {
		if (objects[i].get_type() == Variant::DICTIONARY) {
			all_ids.push_back(_pc_string(objects[i], "id"));
		}
	}
	PackedStringArray ids;
	PackedStringArray always_there; // Characters with an unconditional NPC object (Phase 2).
	int spawns = 0;
	for (int i = 0; i < objects.size(); i++) {
		const Dictionary object = objects[i].get_type() == Variant::DICTIONARY ? Dictionary(objects[i]) : Dictionary();
		const String kind = _pc_string(object, "kind");
		const String object_id = _pc_string(object, "id");
		const String label = _pc_string(object, "name").is_empty() ? object_id : _pc_string(object, "name");
		const Dictionary object_where = _pc_entity("object", object_id); // Reveal selects this object.
		if (!object_id.is_empty()) {
			if (ids.has(object_id)) {
				_pc_add(r_problems, true, vformat(TTR("%s: two objects have the ID %s."), p_area, object_id), p_tab, p_path, object_where);
			}
			ids.push_back(object_id);
		}
		const String condition = _pc_string(object, "condition_switch");
		if ((kind == "npc" || kind == "trigger_3d") && !condition.is_empty() && !p_switches.has(condition)) {
			_pc_add(r_problems, false, vformat(TTR("%s: %s is there only when switch %s, which isn't in the Database."), p_area, label, condition), p_tab, p_path, object_where);
		}
		if (kind == "player_spawn") {
			spawns++;
			const String character_id = _pc_string(object, "character_id");
			if (!character_id.is_empty() && _pc_find_character(p_characters, character_id).is_empty()) {
				_pc_add(r_problems, false, vformat(TTR("%s: the Player Spawn's character %s isn't in characters.json."), p_area, character_id), p_tab, p_path, object_where);
			}
		} else if (kind == "crowd_zone_3d") {
			const String pool = _pc_string(object, "pool");
			if (pool.is_empty()) {
				_pc_add(r_problems, false, vformat(TTR("%s: crowd zone %s has no NPC Pool, so nobody walks in it until Set Ambience Crowd gives one."), p_area, label), p_tab, p_path, object_where);
			} else if (!p_pools.has(pool)) {
				_pc_add(r_problems, false, vformat(TTR("%s: crowd zone %s's pool %s has no NPC presets."), p_area, label, pool), p_tab, p_path, object_where);
			}
			const String behavior = _pc_string(object, "behavior");
			if (!behavior.is_empty() && behavior != "pass_through" && behavior != "stroll_pause") {
				_pc_add(r_problems, false, vformat(TTR("%s: crowd zone %s's Behavior \"%s\" isn't pass_through or stroll_pause."), p_area, label, behavior), p_tab, p_path, object_where);
			}
		} else if (kind == "prop_3d") {
			const String prop_id = _pc_string(object, "prop_id");
			if (StudioScene3D::has_inline_prop(object)) {
				if (Array(Dictionary(object["prop"])["parts"]).is_empty()) {
					_pc_add(r_problems, false, vformat(TTR("%s: prop %s has its own parts list, but it's empty."), p_area, label), p_tab, p_path, object_where);
				}
			} else if (prop_id.is_empty() || StudioPropBuilder::resolve_prop_id(prop_id).is_empty()) {
				_pc_add(r_problems, true, vformat(TTR("%s: prop %s has no prop file in res://props (\"%s\")."), p_area, label, prop_id), p_tab, p_path, object_where);
			} else {
				const String prop_file = StudioPropBuilder::resolve_prop_id(prop_id);
				const Dictionary blueprint = prop_file.get_extension().to_lower() == "json" ? StudioPropBuilder::read_prop(prop_file) : Dictionary();
				if (StudioPropBuilder::is_model_prop(blueprint) && _pc_missing(String(blueprint["model_path"]))) {
					_pc_add(r_problems, false, vformat(TTR("%s: prop %s uses the 3D model %s, which is missing on disk; a magenta box shows instead."), p_area, label, String(blueprint["model_path"])), p_tab, p_path, object_where);
				}
			}
		} else if (kind == "npc") {
			const String character_id = _pc_string(object, "character_id");
			if (character_id.is_empty()) {
				_pc_add(r_problems, false, vformat(TTR("%s: NPC %s has no Character ID."), p_area, label), p_tab, p_path, object_where);
			} else if (_pc_find_character(p_characters, character_id).is_empty()) {
				_pc_add(r_problems, false, vformat(TTR("%s: NPC %s's character %s isn't in characters.json."), p_area, label, character_id), p_tab, p_path, object_where);
			}
			if (!character_id.is_empty()) {
				if (always_there.has(character_id)) {
					_pc_add(r_problems, false, vformat(TTR("%s: NPC %s never appears: an earlier NPC of %s has no Switch condition."), p_area, label, character_id), p_tab, p_path, object_where);
				} else if (condition.is_empty()) {
					always_there.push_back(character_id);
				}
			}
			// Milestone 3 QoL: the NPC's own event.
			const String npc_event = _pc_string(object, "event_id");
			if (!npc_event.is_empty() && !FileAccess::exists(String("res://events").path_join(npc_event + ".json"))) {
				_pc_add(r_problems, true, vformat(TTR("%s: NPC %s runs event %s, which doesn't exist."), p_area, label, npc_event), p_tab, p_path, object_where);
			}
		} else if (kind == "trigger_3d") {
			const String type = _pc_string(object, "trigger_type");
			const String activation = _pc_string(object, "activation");
			if (!activation.is_empty() && activation != "touch" && activation != "action" && activation != "autorun") {
				_pc_add(r_problems, false, vformat(TTR("%s: trigger %s's Activation \"%s\" isn't touch, action or autorun."), p_area, label, activation), p_tab, p_path, object_where);
			}
			const String attach_to = _pc_string(object, "attach_to");
			if (!attach_to.is_empty() && attach_to != "player" && (!all_ids.has(attach_to) || attach_to == object_id)) {
				_pc_add(r_problems, true, vformat(TTR("%s: trigger %s is attached to %s, which isn't an object in this area."), p_area, label, attach_to), p_tab, p_path, object_where);
			}
			const String video = _pc_string(object, "transition_video");
			if (type == "exit" && !video.is_empty() && _pc_missing(video)) {
				_pc_add(r_problems, true, vformat(TTR("%s: exit %s's transition video %s is missing."), p_area, label, video), p_tab, p_path, object_where);
			}
			// rm-studio only: an inline rm_cmd is checked like the event command it stands for.
			const Variant rm_cmd_value = object.get("rm_cmd", Variant());
			const bool has_rm_cmd = !StudioRmGizmos::inline_command(object).is_empty();
			if (rm_cmd_value.get_type() != Variant::NIL && !has_rm_cmd) {
				_pc_add(r_problems, true, vformat(TTR("%s: trigger %s's inline RM command isn't rm_set_zone, rm_run_action, rm_campfire, rm_trio_action, rm_minigame, rm_command or an RM command string."), p_area, label), p_tab, p_path, object_where);
			} else if (has_rm_cmd) {
				bool rm_error = false;
				const String rm_problem = StudioRmEvents::check_command(StudioRmGizmos::inline_command(object), rm_error);
				if (!rm_problem.is_empty()) {
					_pc_add(r_problems, rm_error, vformat(TTR("%s: trigger %s's inline RM command: %s"), p_area, label, rm_problem), p_tab, p_path, object_where);
				}
			}
			if (type == "event") {
				const String event_id = _pc_string(object, "event_id");
				if (event_id.is_empty() && has_rm_cmd) {
					// rm-studio only: the inline RM command is the trigger's action.
				} else if (event_id.is_empty()) {
					_pc_add(r_problems, false, vformat(TTR("%s: event trigger %s has no Event ID."), p_area, label), p_tab, p_path, object_where);
				} else if (!FileAccess::exists(String("res://events").path_join(event_id + ".json"))) {
					_pc_add(r_problems, true, vformat(TTR("%s: trigger %s runs event %s, which doesn't exist."), p_area, label, event_id), p_tab, p_path, object_where);
				}
			} else if (type == "exit") {
				const String target_scene = _pc_string(object, "target_scene");
				const String target_door = _pc_string(object, "target_door");
				if (target_scene.is_empty() && target_door.is_empty()) {
					_pc_add(r_problems, true, vformat(TTR("%s: exit %s has no Target Scene or Target Door."), p_area, label), p_tab, p_path, object_where);
				}
				if (!target_scene.is_empty() && !_pc_area_exists(target_scene)) {
					_pc_add(r_problems, true, vformat(TTR("%s: exit %s leads to %s, which isn't in res://scenes or res://maps."), p_area, label, target_scene), p_tab, p_path, object_where);
				}
				if (!target_door.is_empty() && !p_doors_3d.has(target_door) && StudioDoors::find_area_of_door(p_areas, target_door) < 0) {
					_pc_add(r_problems, true, vformat(TTR("%s: exit %s's Target Door %s isn't in any scene or map."), p_area, label, target_door), p_tab, p_path, object_where);
				}
			}
		}
		if (kind == "sprite_2d" || kind == "npc" || kind == "player_spawn") {
			const String texture = _pc_string(object, "texture_path");
			if (!texture.is_empty() && _pc_missing(texture)) {
				_pc_add(r_problems, true, vformat(TTR("%s: %s's texture %s is missing."), p_area, label, texture), p_tab, p_path, object_where);
			}
		}
	}
	// Tiles, the ground texture, hierarchy folders and volumetric rays.
	PackedStringArray folder_ids;
	const Array folders = _pc_array(p_data, "folders");
	for (int i = 0; i < folders.size(); i++) {
		if (folders[i].get_type() == Variant::DICTIONARY) {
			folder_ids.push_back(_pc_string(folders[i], "id"));
		}
	}
	for (int i = 0; i < objects.size(); i++) {
		const Dictionary object = objects[i].get_type() == Variant::DICTIONARY ? Dictionary(objects[i]) : Dictionary();
		const String object_id = _pc_string(object, "id");
		const String label = _pc_string(object, "name").is_empty() ? object_id : _pc_string(object, "name");
		const String folder_id = _pc_string(object, "folder_id");
		if (!folder_id.is_empty() && !folder_ids.has(folder_id)) {
			_pc_add(r_problems, false, vformat(TTR("%s: %s is in folder %s, which the area doesn't list; the editor shows it unfoldered."), p_area, label, folder_id), p_tab, p_path, _pc_entity("object", object_id));
		}
		if (_pc_string(object, "kind") == "tile_3d") {
			const String texture = _pc_string(object, "texture_path");
			if (texture.is_empty() || _pc_missing(texture)) {
				_pc_add(r_problems, true, vformat(TTR("%s: tile %s's atlas \"%s\" is missing; it shows in magenta."), p_area, label, texture), p_tab, p_path, _pc_entity("object", object_id));
			}
		}
	}
	const Dictionary ground = _pc_dict(p_data, "floor_texture");
	if (ground.get("enabled", false).booleanize()) {
		const String texture = _pc_string(ground, "texture_path");
		if (texture.is_empty() || _pc_missing(texture)) {
			_pc_add(r_problems, true, vformat(TTR("%s: the Floor Texture \"%s\" is missing, so no ground shows."), p_area, texture), p_tab, p_path);
		}
	}
	const Array lights = _pc_array(p_data, "lights");
	for (int i = 0; i < lights.size(); i++) {
		const Dictionary light = lights[i].get_type() == Variant::DICTIONARY ? Dictionary(lights[i]) : Dictionary();
		const String light_id = _pc_string(light, "id");
		const String label = _pc_string(light, "name").is_empty() ? light_id : _pc_string(light, "name");
		const Dictionary where = _pc_entity("light", light_id);
		if (light.get("god_ray", false).booleanize() && _pc_string(light, "type") == "directional") {
			_pc_add(r_problems, false, vformat(TTR("%s: light %s has God Ray on, but only spot and omni lights have rays."), p_area, label), p_tab, p_path, where);
		}
		const Variant opacity = light.get("ray_opacity", Variant());
		if (opacity.get_type() != Variant::NIL && ((opacity.get_type() != Variant::INT && opacity.get_type() != Variant::FLOAT) || double(opacity) < 0 || double(opacity) > 1)) {
			_pc_add(r_problems, false, vformat(TTR("%s: light %s's Ray Opacity isn't a number from 0 to 1."), p_area, label), p_tab, p_path, where);
		}
	}
	if (spawns == 0) {
		_pc_add(r_problems, false, vformat(TTR("%s has no Player Spawn; Play will start the player at the scene's start point."), p_area), p_tab, p_path);
	} else if (spawns > 1) {
		_pc_add(r_problems, true, vformat(TTR("%s has %d Player Spawns; a scene has one."), p_area, spawns), p_tab, p_path);
	}
	PackedStringArray seen_markers;
	for (const String &marker_id : _pc_marker_ids(p_data)) {
		if (marker_id.is_empty()) {
			_pc_add(r_problems, false, vformat(TTR("%s: a Camera Angle Marker has no ID, so Camera Move can't use it."), p_area), p_tab, p_path);
		} else if (seen_markers.has(marker_id)) {
			_pc_add(r_problems, true, vformat(TTR("%s: two Camera Angle Markers have the ID %s."), p_area, marker_id), p_tab, p_path, _pc_entity("marker", marker_id));
		}
		seen_markers.push_back(marker_id);
	}
}

// ---------------------------------------------------------------------------

static void _scan_areas(Array &r_problems, const PackedStringArray &p_switches, const PackedStringArray &p_library, const PackedStringArray &p_pools, const Array &p_characters, const String &p_only = String()) {
	PackedStringArray doors_3d;
	PackedStringArray all_markers;
	_pc_collect_3d(doors_3d, all_markers);
	const Array areas = StudioDoors::list_areas();
	// Door ID -> how many areas have it.
	Dictionary door_count;
	for (int a = 0; a < areas.size(); a++) {
		for (const String &door : PackedStringArray(Dictionary(areas[a])["doors"])) {
			door_count[door] = int(door_count.get(door, 0)) + 1;
		}
	}
	const char *dirs[] = { "res://scenes", "res://maps" };
	for (int k = 0; k < 2; k++) {
		const String tab = k == 0 ? "story" : "maps";
		for (const String &path : _pc_files(dirs[k], "json")) {
			if (!p_only.is_empty() && path != p_only) {
				continue;
			}
			Dictionary data;
			String error;
			if (!_pc_read(path, data, error)) {
				_pc_add(r_problems, true, vformat(TTR("%s can't be read (%s)."), path.get_file(), error), tab, path);
				continue;
			}
			const String area = path.get_file().get_basename();
			if (StudioScene3D::is_3d(data)) {
				_scan_area_3d(r_problems, data, area, tab, path, p_characters, areas, doors_3d, p_switches, p_pools);
				continue;
			}
			// Doors.
			const Array exits = _pc_array(data, "exits");
			for (int i = 0; i < exits.size(); i++) {
				const Dictionary exit = exits[i].get_type() == Variant::DICTIONARY ? Dictionary(exits[i]) : Dictionary();
				const String id = _pc_string(exit, "id");
				const String target = _pc_string(exit, "target_door");
				if (int(door_count.get(id, 0)) > 1) {
					_pc_add(r_problems, true, vformat(TTR("%s: Door ID %s is used in more than one area."), area, id), tab, path, _pc_entity("exits", id));
				}
				if (!target.is_empty() && StudioDoors::find_area_of_door(areas, target) < 0) {
					_pc_add(r_problems, true, vformat(TTR("%s: door %s leads to %s, which no scene or map has."), area, id, target), tab, path, _pc_entity("exits", id));
				} else if (target.is_empty() && (!_pc_string(exit, "target_scene").is_empty() || !_pc_string(exit, "target_id").is_empty())) {
					_pc_add(r_problems, false, vformat(TTR("%s: door %s still uses an older target; pick a Target Door."), area, id), tab, path, _pc_entity("exits", id));
				}
				if (_pc_string(exit, "transition") == "video" && _pc_missing(_pc_string(exit, "transition_video"))) {
					_pc_add(r_problems, true, vformat(TTR("%s: door %s's transition video %s is missing."), area, id, _pc_string(exit, "transition_video")), tab, path, _pc_entity("exits", id));
				}
			}
			// Triggers.
			const Array triggers = _pc_array(data, "triggers");
			for (int i = 0; i < triggers.size(); i++) {
				const Dictionary trigger = triggers[i].get_type() == Variant::DICTIONARY ? Dictionary(triggers[i]) : Dictionary();
				const String id = _pc_string(trigger, "id");
				const String event_id = _pc_string(trigger, "event_id");
				const String dialogue_id = _pc_string(trigger, "dialogue_id");
				if (!event_id.is_empty() && !FileAccess::exists(String("res://events").path_join(event_id + ".json"))) {
					_pc_add(r_problems, true, vformat(TTR("%s: trigger %s runs event %s, which doesn't exist."), area, id, event_id), tab, path, _pc_entity("triggers", id));
				} else if (event_id.is_empty() && dialogue_id.is_empty()) {
					_pc_add(r_problems, false, vformat(TTR("%s: trigger %s has no event."), area, id), tab, path, _pc_entity("triggers", id));
				} else if (event_id.is_empty() && StudioDialogueEditor::find_dialogue_path(dialogue_id).is_empty()) {
					_pc_add(r_problems, true, vformat(TTR("%s: trigger %s plays dialogue %s, which doesn't exist."), area, id, dialogue_id), tab, path, _pc_entity("triggers", id));
				}
			}
			// Stage 4D Part 2: lights and god rays (IDs and Switch conditions), autorun triggers, display
			// names, Prop Library links and the ambience crowd.
			const char *fx_keys[] = { "lights", "god_rays" };
			for (const char *fx_key : fx_keys) {
				const Array fx = _pc_array(data, fx_key);
				PackedStringArray seen;
				for (int i = 0; i < fx.size(); i++) {
					const Dictionary entity = fx[i].get_type() == Variant::DICTIONARY ? Dictionary(fx[i]) : Dictionary();
					const String id = _pc_string(entity, "id");
					const String what = String(fx_key) == "lights" ? TTR("light") : TTR("god ray");
					if (id.is_empty()) {
						_pc_add(r_problems, false, vformat(TTR("%s: %s %d has no ID, so Set Light / Ray can't reach it."), area, what, i + 1), tab, path);
					} else if (seen.has(id)) {
						_pc_add(r_problems, false, vformat(TTR("%s: %s ID %s is used more than once; Set Light / Ray changes all of them."), area, what, id), tab, path, _pc_entity(fx_key, id));
					}
					seen.push_back(id);
					const String condition = _pc_string(entity, "condition_switch");
					if (!condition.is_empty() && !p_switches.has(condition)) {
						_pc_add(r_problems, false, vformat(TTR("%s: %s %s shows only when switch %s, which isn't in the Database."), area, what, id, condition), tab, path, _pc_entity(fx_key, id));
					}
				}
			}
			for (int i = 0; i < triggers.size(); i++) {
				const Dictionary trigger = triggers[i].get_type() == Variant::DICTIONARY ? Dictionary(triggers[i]) : Dictionary();
				if (_pc_string(trigger, "type") != "auto") {
					continue;
				}
				const String id = _pc_string(trigger, "id");
				const bool once = trigger.get("once", true).get_type() == Variant::BOOL ? bool(trigger.get("once", true)) : true;
				if (!once && _pc_string(trigger, "condition_switch").is_empty()) {
					_pc_add(r_problems, false, vformat(TTR("%s: autorun trigger %s has Once off and no Switch condition, so it runs every time the area is entered."), area, id), tab, path, _pc_entity("triggers", id));
				}
			}
			const char *named_keys[] = { "props", "exits", "triggers" };
			for (const char *named_key : named_keys) {
				const Array named = _pc_array(data, named_key);
				for (int i = 0; i < named.size(); i++) {
					const Dictionary entity = named[i].get_type() == Variant::DICTIONARY ? Dictionary(named[i]) : Dictionary();
					const String display_name = _pc_string(entity, "display_name");
					if (display_name.length() > 40 || display_name.contains("\n")) {
						_pc_add(r_problems, false, vformat(TTR("%s: %s's Display Name is long or has a line break; nameplates show one short line."), area, _pc_string(entity, "id")), tab, path, _pc_entity(named_key, _pc_string(entity, "id")));
					}
					const String library = _pc_string(entity, "library_id");
					if (!library.is_empty() && !p_library.has(library)) {
						_pc_add(r_problems, false, vformat(TTR("%s: prop %s came from library prop %s, which the Prop Library no longer has."), area, _pc_string(entity, "id"), library), tab, path, _pc_entity(named_key, _pc_string(entity, "id")));
					}
				}
			}
			const String pool = _pc_string(data, "ambience_pool");
			if (!pool.is_empty() && !p_pools.has(pool)) {
				_pc_add(r_problems, false, vformat(TTR("%s: the ambience pool %s has no NPC presets."), area, pool), tab, path);
			}
			// Files: layer, prop, tileset and music paths.
			const Array layers = _pc_array(data, "layers");
			for (int i = 0; i < layers.size() && k == 0; i++) {
				const String texture = layers[i].get_type() == Variant::DICTIONARY ? _pc_string(layers[i], "texture") : String();
				if (_pc_missing(texture)) {
					_pc_add(r_problems, true, vformat(TTR("%s: layer image %s is missing."), area, texture), tab, path);
				}
			}
			const Array props = _pc_array(data, "props");
			for (int i = 0; i < props.size(); i++) {
				const String texture = props[i].get_type() == Variant::DICTIONARY ? _pc_string(props[i], "texture") : String();
				if (_pc_missing(texture)) {
					_pc_add(r_problems, true, vformat(TTR("%s: prop image %s is missing."), area, texture), tab, path, _pc_entity("props", _pc_string(props[i], "id")));
				}
			}
			for (const char *key : { "tileset", "music" }) {
				if (_pc_missing(_pc_string(data, key))) {
					_pc_add(r_problems, true, vformat(TTR("%s: %s %s is missing."), area, key, _pc_string(data, key)), tab, path);
				}
			}
		}
	}
}

static void _scan_events(Array &r_problems, const PackedStringArray &p_switches, const PackedStringArray &p_light_ids, const Array &p_characters) {
	const Array areas = StudioDoors::list_areas();
	PackedStringArray doors_3d;
	PackedStringArray all_markers; // Milestone 3: every Camera Angle Marker ID in a 3D scene or map.
	_pc_collect_3d(doors_3d, all_markers);
	// Transform Prop: every object ID in a scene or map (by kind), for events without a Preview Scene.
	Dictionary all_object_kinds;
	static const char *OBJECT_AREA_DIRS[] = { "res://scenes", "res://maps" };
	for (const char *dir : OBJECT_AREA_DIRS) {
		for (const String &area_path : _pc_files(dir, "json")) {
			Dictionary area;
			String area_error;
			if (!_pc_read(area_path, area, area_error)) {
				continue;
			}
			const Array objects = _pc_array(area, "objects");
			for (int i = 0; i < objects.size(); i++) {
				const String object_id = objects[i].get_type() == Variant::DICTIONARY ? _pc_string(objects[i], "id") : String();
				if (!object_id.is_empty() && !all_object_kinds.has(object_id)) {
					all_object_kinds[object_id] = _pc_string(objects[i], "kind");
				}
			}
		}
	}
	for (const String &path : _pc_files("res://events", "json")) {
		Dictionary data;
		String error;
		const String id = path.get_file().get_basename();
		if (!_pc_read(path, data, error)) {
			_pc_add(r_problems, true, vformat(TTR("Event %s can't be read (%s)."), id, error), "events", path);
			continue;
		}
		const Array commands = _pc_array(data, "commands");
		// Milestone 3: Camera Move markers are checked against the event's Preview Scene when it has one.
		const String preview_scene = _pc_string(data, "preview_scene");
		bool has_preview = false;
		PackedStringArray preview_markers;
		Dictionary preview_object_kinds; // Object ID -> kind, for Transform Prop.
		if (!preview_scene.is_empty()) {
			Dictionary preview;
			String preview_error;
			const String scene_path = String("res://scenes").path_join(preview_scene + ".json");
			const String preview_path = FileAccess::exists(scene_path) ? scene_path : String("res://maps").path_join(preview_scene + ".json");
			if (!_pc_read(preview_path, preview, preview_error) || !StudioScene3D::is_3d(preview)) {
				_pc_add(r_problems, false, vformat(TTR("Event %s: Preview Scene %s isn't a 3D scene or map."), id, preview_scene), "events", path);
			} else {
				has_preview = true;
				preview_markers = _pc_marker_ids(preview);
				const Array preview_objects = _pc_array(preview, "objects");
				for (int o = 0; o < preview_objects.size(); o++) {
					if (preview_objects[o].get_type() == Variant::DICTIONARY) {
						preview_object_kinds[_pc_string(preview_objects[o], "id")] = _pc_string(preview_objects[o], "kind");
					}
				}
			}
		}
		Vector<String> open; // Block heads still waiting for their end.
		for (int i = 0; i < commands.size(); i++) {
			const Dictionary command = commands[i].get_type() == Variant::DICTIONARY ? Dictionary(commands[i]) : Dictionary();
			const String cmd = _pc_string(command, "cmd");
			const Dictionary at = _pc_at("command", i);
			// Block structure: else only in an if, when only in a choice, end closes the innermost block.
			if (StudioRmEvents::is_if_head(cmd) || cmd == "choice" || cmd == "random_branch") { // rm-studio only: is_if_head() adds rm_if_condition.
				open.push_back(cmd);
			} else if (cmd == "else" || cmd == "when" || cmd == "end") {
				const bool fits = !open.is_empty() && (cmd == "end" || (cmd == "else" && StudioRmEvents::is_if_head(open[open.size() - 1])) || (cmd == "when" && (open[open.size() - 1] == "choice" || open[open.size() - 1] == "random_branch")));
				if (!fits) {
					_pc_add(r_problems, true, vformat(TTR("Event %s, row %d: %s is out of place."), id, i + 1, cmd), "events", path, at);
				} else if (cmd == "end") {
					open.resize(open.size() - 1);
				}
			}
			// References.
			if (StudioRmEvents::is_rm_command(cmd)) { // rm-studio only.
				bool rm_error = false;
				const String rm_problem = StudioRmEvents::check_command(command, rm_error);
				if (!rm_problem.is_empty()) {
					_pc_add(r_problems, rm_error, vformat(TTR("Event %s, row %d: %s"), id, i + 1, rm_problem), "events", path, at);
				}
			} else if (cmd == "minigame" && StudioRmEvents::is_rm_command_string(_pc_string(command, "minigame_id"))) { // rm-studio only.
				bool rm_error = false;
				const String rm_problem = StudioRmEvents::check_command_string(_pc_string(command, "minigame_id"), rm_error);
				if (!rm_problem.is_empty()) {
					_pc_add(r_problems, rm_error, vformat(TTR("Event %s, row %d: %s"), id, i + 1, rm_problem), "events", path, at);
				}
			} else if (cmd == "dialogue" &&StudioDialogueEditor::find_dialogue_path(_pc_string(command, "title")).is_empty()) {
				_pc_add(r_problems, true, vformat(TTR("Event %s, row %d: no dialogue has the Title \"%s\"."), id, i + 1, _pc_string(command, "title")), "events", path, at);
			} else if (cmd == "set_flag" && !p_switches.has(_pc_string(command, "flag"))) {
				_pc_add(r_problems, false, vformat(TTR("Event %s, row %d: switch %s isn't in the Database."), id, i + 1, _pc_string(command, "flag")), "events", path, at);
			} else if (cmd == "if" && _pc_string(command, "kind") == "flag" && !p_switches.has(_pc_string(command, "key"))) {
				_pc_add(r_problems, false, vformat(TTR("Event %s, row %d: switch %s isn't in the Database."), id, i + 1, _pc_string(command, "key")), "events", path, at);
			} else if (cmd == "common_event" && !FileAccess::exists(String("res://events").path_join(_pc_string(command, "event_id") + ".json"))) {
				_pc_add(r_problems, true, vformat(TTR("Event %s, row %d: common event %s doesn't exist."), id, i + 1, _pc_string(command, "event_id")), "events", path, at);
			} else if (cmd == "change_area" && StudioDoors::find_area_of_door(areas, _pc_string(command, "door_id")) < 0) {
				_pc_add(r_problems, true, vformat(TTR("Event %s, row %d: no scene or map has door %s."), id, i + 1, _pc_string(command, "door_id")), "events", path, at);
			} else if (cmd == "random_branch") {
				int total = 0;
				const int branches = CLAMP(int(command.get("branches", 2)), 2, 4);
				for (int b = 0; b < branches; b++) {
					const Variant weight = command.get(vformat("weight_%d", b + 1), 50);
					total += (weight.get_type() == Variant::INT || weight.get_type() == Variant::FLOAT) ? MAX(0, int(weight)) : 0;
				}
				if (total <= 0) {
					_pc_add(r_problems, true, vformat(TTR("Event %s, row %d: every Random Branch weight is 0, so no branch runs."), id, i + 1), "events", path, at);
				}
			} else if (cmd == "weather_3d" && !StudioWeather3D::is_preset(_pc_string(command, "preset"))) {
				_pc_add(r_problems, false, vformat(TTR("Event %s, row %d: \"%s\" isn't a weather preset; it clears the weather."), id, i + 1, _pc_string(command, "preset")), "events", path, at);
			} else if (cmd == "weather_3d" && !_pc_string(command, "color").is_empty() && !Color::html_is_valid(_pc_string(command, "color"))) {
				_pc_add(r_problems, false, vformat(TTR("Event %s, row %d: weather color \"%s\" isn't a hex color; the preset's own is used."), id, i + 1, _pc_string(command, "color")), "events", path, at);
			} else if (cmd == "transform_prop") {
				// The event's Preview Scene when it has one, else any scene or map.
				const String target = _pc_string(command, "target");
				const Dictionary &kinds = has_preview ? preview_object_kinds : all_object_kinds;
				if (target.is_empty()) {
					_pc_add(r_problems, false, vformat(TTR("Event %s, row %d: Transform Prop has no object picked; it's skipped."), id, i + 1), "events", path, at);
				} else if (!kinds.has(target)) {
					_pc_add(r_problems, false, has_preview ? vformat(TTR("Event %s, row %d: Transform Prop's object \"%s\" isn't in the Preview Scene %s."), id, i + 1, target, preview_scene) : vformat(TTR("Event %s, row %d: no scene or map has an object \"%s\" for Transform Prop."), id, i + 1, target), "events", path, at);
				} else if (!StudioPropMotion::is_movable_kind(String(kinds[target]))) {
					_pc_add(r_problems, false, vformat(TTR("Event %s, row %d: \"%s\" is a %s; Transform Prop moves props, tiles and sprites (use Move for characters)."), id, i + 1, target, String(kinds[target])), "events", path, at);
				}
			} else if (cmd == "set_light" && (_pc_string(command, "target").is_empty() || !p_light_ids.has(_pc_string(command, "target")))) {
				_pc_add(r_problems, false, vformat(TTR("Event %s, row %d: no scene or map has a light or god ray \"%s\"."), id, i + 1, _pc_string(command, "target")), "events", path, at);
			} else if (cmd == "set_light" && command.get("change_ray", false).booleanize() && double(command.get("ray_opacity", -1)) > 1) {
				_pc_add(r_problems, false, vformat(TTR("Event %s, row %d: Ray Opacity is above 1; use 0 to 1, or -1 to keep the light's own."), id, i + 1), "events", path, at);
			} else if (cmd == "set_movement_3d" && _pc_string(command, "movement") != "side" && _pc_string(command, "movement") != "free") {
				_pc_add(r_problems, false, vformat(TTR("Event %s, row %d: movement \"%s\" isn't side or free; side is used."), id, i + 1, _pc_string(command, "movement")), "events", path, at);
			} else if (cmd == "set_character" && _pc_find_character(p_characters, _pc_string(command, "character_id")).is_empty()) {
				_pc_add(r_problems, true, vformat(TTR("Event %s, row %d: character \"%s\" isn't in characters.json."), id, i + 1, _pc_string(command, "character_id")), "events", path, at);
			} else if (cmd == "camera_move" && !_pc_string(command, "marker_id").is_empty() && _pc_string(command, "marker_id") != StudioCameraDirector::BASE_MARKER) {
				const String marker_id = _pc_string(command, "marker_id");
				if (has_preview && !preview_markers.has(marker_id)) {
					_pc_add(r_problems, false, vformat(TTR("Event %s, row %d: Camera Angle Marker %s isn't in the Preview Scene %s."), id, i + 1, marker_id, preview_scene), "events", path, at);
				} else if (!has_preview && !all_markers.has(marker_id)) {
					_pc_add(r_problems, true, vformat(TTR("Event %s, row %d: no 3D scene or map has a Camera Angle Marker %s."), id, i + 1, marker_id), "events", path, at);
				}
			} else if ((cmd == "sfx" || cmd == "cutscene" || cmd == "show_image" || (cmd == "music" && _pc_string(command, "action") != "fade_out")) && (_pc_string(command, "path").is_empty() || _pc_missing(_pc_string(command, "path")))) {
				_pc_add(r_problems, true, vformat(TTR("Event %s, row %d: %s file %s is missing."), id, i + 1, cmd, _pc_string(command, "path")), "events", path, at);
			} else if (cmd == "emote" && !StudioDatabasePage::list_ids(StudioDatabasePage::REG_BALLOONS).has(_pc_string(command, "balloon"))) {
				const String balloon = _pc_string(command, "balloon");
				_pc_add(r_problems, true, vformat(TTR("Event %s, row %d: balloon \"%s\" isn't in Database > Balloons."), id, i + 1, balloon.is_empty() ? TTR("(none)") : balloon), "events", path, at);
			}
		}
		if (!open.is_empty()) {
			_pc_add(r_problems, true, vformat(TTR("Event %s: %d block(s) have no end."), id, open.size()), "events", path);
		}
	}
}

// The characters.json record a speaker name matches (ID, display name, or <name> in <inst>_char_<name>).
static Dictionary _pc_find_character(const Array &p_characters, const String &p_name) {
	const String wanted = p_name.strip_edges().to_lower();
	for (int i = 0; i < p_characters.size() && !wanted.is_empty(); i++) {
		const Dictionary character = p_characters[i].get_type() == Variant::DICTIONARY ? Dictionary(p_characters[i]) : Dictionary();
		const String id = _pc_string(character, "id").to_lower();
		if (id == wanted || _pc_string(character, "display_name").to_lower() == wanted || id.ends_with("_char_" + wanted)) {
			return character;
		}
	}
	return Dictionary();
}

static bool _pc_has_key(const Dictionary &p_map, const String &p_key) {
	const Array keys = p_map.keys();
	for (int i = 0; i < keys.size(); i++) {
		if (String(keys[i]).to_lower() == p_key.to_lower()) {
			return true;
		}
	}
	return false;
}

static void _scan_dialogue(Array &r_problems, const Array &p_characters, const PackedStringArray &p_switches) {
	const PackedStringArray box_ids = StudioDialogueBoxes::list_ids(); // DEFAULT and the registered boxes, uppercase.
	for (const String &path : _pc_files("res://dialogue", "json")) {
		Dictionary data;
		String error;
		const String file = path.get_file();
		if (!_pc_read(path, data, error)) {
			_pc_add(r_problems, true, vformat(TTR("Dialogue %s can't be read (%s)."), file, error), "dialogue", path);
			continue;
		}
		const String title = _pc_string(data, "title");
		if (title.is_empty()) {
			_pc_add(r_problems, true, vformat(TTR("Dialogue %s has no Title."), file), "dialogue", path);
		}
		const String name = title.is_empty() ? file.get_basename() : title;
		const Array script = _pc_array(data, "script");
		for (int n = 0; n < script.size(); n++) {
			const String line = script[n].get_type() == Variant::STRING ? String(script[n]).strip_edges() : String();
			const Dictionary at = _pc_at("line", n);
			if (line.is_empty() || line.begins_with("#") || line.begins_with("@ ") || line.begins_with("@choice") || line == "@endif") {
				continue;
			}
			// `& <BOX_ID>`: a renamed or deleted box isn't rewritten in scripts, so it's reported here.
			String box_id;
			if (StudioDialogueBoxes::parse_directive(line, box_id)) {
				if (!box_ids.has(box_id)) {
					_pc_add(r_problems, false, vformat(TTR("%s line %d: dialogue box %s isn't in the Database (Dialogue Boxes); the default box is used."), name, n + 1, box_id), "dialogue", path, at);
				}
				continue;
			}
			if (line.begins_with("@set ") || line.begins_with("@if ")) {
				const String body = line.substr(line.begins_with("@set ") ? 5 : 4);
				const String flag = body.get_slicec('=', 0).strip_edges();
				if (!flag.is_empty() && !p_switches.has(flag)) {
					_pc_add(r_problems, false, vformat(TTR("%s line %d: switch %s isn't in the Database."), name, n + 1, flag), "dialogue", path, at);
				}
				continue;
			}
			// Speaker [Expression]: text. Only speakers who are known characters are checked.
			const int colon = line.find(":");
			if (colon <= 0) {
				continue;
			}
			String prefix = line.substr(0, colon).strip_edges();
			String text = line.substr(colon + 1);
			String expression;
			const int open = prefix.find("[");
			if (open >= 0 && prefix.find("]", open) > open) {
				expression = prefix.substr(open + 1, prefix.find("]", open) - open - 1).strip_edges();
				prefix = prefix.substr(0, open).strip_edges();
			}
			const Dictionary character = _pc_find_character(p_characters, prefix);
			if (character.is_empty()) {
				continue;
			}
			const Dictionary expressions = _pc_dict(character, "expressions");
			const Dictionary voices = _pc_dict(character, "voices");
			PackedStringArray tags;
			if (!expression.is_empty()) {
				tags.push_back(expression);
			}
			for (int i = 0; i < text.length(); i++) {
				if (text[i] == '[') {
					const int close = text.find("]", i + 1);
					if (close < 0) {
						break;
					}
					tags.push_back(text.substr(i + 1, close - i - 1).strip_edges());
					i = close;
				} else if (text[i] == ':') {
					const int end = text.find(":", i + 1);
					const String tag = end > i + 1 ? text.substr(i + 1, end - i - 1) : String();
					if (tag.is_valid_ascii_identifier()) {
						if (!_pc_has_key(voices, tag)) {
							_pc_add(r_problems, false, vformat(TTR("%s line %d: %s has no voice :%s:."), name, n + 1, prefix, tag), "dialogue", path, at);
						}
						i = end;
					}
				}
			}
			for (const String &tag : tags) {
				const String upper = tag.to_upper();
				bool control = false;
				for (const char *name_tag : CONTROL_TAGS) {
					control = control || upper == name_tag;
				}
				for (const char *start : CONTROL_PREFIXES) {
					control = control || upper.begins_with(start);
				}
				if (!control && !_pc_has_key(expressions, tag)) {
					_pc_add(r_problems, false, vformat(TTR("%s line %d: %s has no [%s] expression."), name, n + 1, prefix, tag), "dialogue", path, at);
				}
			}
		}
	}
}

static void _scan_data(Array &r_problems, const Array &p_characters) {
	const String characters_path = "res://data/characters.json";
	for (int i = 0; i < p_characters.size(); i++) {
		const Dictionary character = p_characters[i].get_type() == Variant::DICTIONARY ? Dictionary(p_characters[i]) : Dictionary();
		const String id = _pc_string(character, "id");
		Dictionary where;
		where["character_id"] = id;
		for (const char *key : { "sprite_sheet", "rpg_sprite_sheet", "portrait_sheet" }) {
			if (_pc_missing(_pc_string(character, key))) {
				_pc_add(r_problems, true, vformat(TTR("Character %s: %s %s is missing."), id, key, _pc_string(character, key)), "characters", characters_path, where);
			}
		}
		const Dictionary voices = _pc_dict(character, "voices");
		const Array tags = voices.keys();
		for (int v = 0; v < tags.size(); v++) {
			const String file = voices[tags[v]].get_type() == Variant::STRING ? String(voices[tags[v]]) : String();
			if (file.is_empty() || _pc_missing(file)) {
				_pc_add(r_problems, true, vformat(TTR("Character %s: voice :%s: file %s is missing."), id, String(tags[v]), file), "characters", characters_path, where);
			}
		}
	}
	Dictionary items;
	String error;
	if (FileAccess::exists("res://data/items.json") && _pc_read("res://data/items.json", items, error)) {
		const Array rows = _pc_array(items, "items");
		for (int i = 0; i < rows.size(); i++) {
			const String icon = rows[i].get_type() == Variant::DICTIONARY ? _pc_string(rows[i], "icon") : String();
			if (_pc_missing(icon)) {
				_pc_add(r_problems, true, vformat(TTR("Item %s: icon %s is missing."), _pc_string(rows[i], "id"), icon), "database", "res://data/items.json");
			}
		}
	}
	// Stage 4D Part 2: Music, SFX, Custom Shaders and the Prop Library point at files.
	const StudioDatabasePage::Registry registries[] = { StudioDatabasePage::REG_MUSIC, StudioDatabasePage::REG_SFX, StudioDatabasePage::REG_SHADERS, StudioDatabasePage::REG_PROPS, StudioDatabasePage::REG_BALLOONS };
	// 3D model props (Prop Library > Import 3D Model): the blueprint's model must still be on disk.
	for (const String &prop_file : StudioPropBuilder::list_prop_files()) {
		if (prop_file.get_extension().to_lower() != "json") {
			continue;
		}
		const Dictionary blueprint = StudioPropBuilder::read_prop(prop_file);
		if (StudioPropBuilder::is_model_prop(blueprint) && _pc_missing(String(blueprint["model_path"]))) {
			_pc_add(r_problems, false, vformat(TTR("Prop %s: its 3D model %s is missing on disk."), prop_file.get_file().get_basename(), String(blueprint["model_path"])), "database", prop_file);
		} else if (StudioPropBuilder::is_model_prop(blueprint) && !String(blueprint.get("node_path", "")).is_empty() && !StudioPropBuilder::model_has_node(String(blueprint["model_path"]), String(blueprint["node_path"]))) {
			_pc_add(r_problems, false, vformat(TTR("Prop %s: node_path \"%s\" doesn't exist inside %s; the whole model shows instead."), prop_file.get_file().get_basename(), String(blueprint["node_path"]), String(blueprint["model_path"])), "database", prop_file);
		}
	}
	const char *registry_files[] = { "res://data/music.json", "res://data/sfx.json", "res://data/shaders.json", "res://data/prop_library.json", "res://data/balloons.json" };
	for (int r = 0; r < 5; r++) {
		const Array rows = StudioDatabasePage::list_entries(registries[r]);
		const String key = registries[r] == StudioDatabasePage::REG_PROPS ? "texture" : (registries[r] == StudioDatabasePage::REG_BALLOONS ? "texture_path" : "path");
		for (int i = 0; i < rows.size(); i++) {
			const Dictionary row = rows[i];
			const String id = _pc_string(row, "id");
			const String file = _pc_string(row, key);
			Dictionary where;
			where["registry"] = int(registries[r]);
			where["entry_id"] = id;
			if ((file.is_empty() && registries[r] != StudioDatabasePage::REG_PROPS) || _pc_missing(file)) {
				_pc_add(r_problems, true, vformat(TTR("Database %s: file %s is missing."), id, file.is_empty() ? TTR("(none)") : file), "database", registry_files[r], where);
			}
			if (registries[r] == StudioDatabasePage::REG_MUSIC) {
				const double loop_start = row.get("loop_start", 0.0);
				const double loop_end = row.get("loop_end", 0.0);
				if (loop_end > 0 && loop_end <= loop_start) {
					_pc_add(r_problems, false, vformat(TTR("Music %s: Loop End (%ss) isn't after Loop Start (%ss)."), id, String::num(loop_end, 2), String::num(loop_start, 2)), "database", registry_files[r], where);
				}
			}
			if (registries[r] == StudioDatabasePage::REG_SHADERS && !file.is_empty() && file.get_extension().to_lower() != "gdshader") {
				_pc_add(r_problems, false, vformat(TTR("Shader %s: %s isn't a .gdshader file."), id, file), "database", registry_files[r], where);
			}
		}
	}
	// Dialogue boxes: an empty image is the code-drawn box; a set one must load and fit its slices.
	{
		const char *boxes_file = "res://data/dialogue_boxes.json";
		const Array rows = StudioDatabasePage::list_entries(StudioDatabasePage::REG_DIALOGUE_BOXES);
		PackedStringArray seen;
		for (int i = 0; i < rows.size(); i++) {
			const Dictionary row = rows[i];
			const String id = _pc_string(row, "id");
			Dictionary where;
			where["registry"] = int(StudioDatabasePage::REG_DIALOGUE_BOXES);
			where["entry_id"] = id;
			if (!StudioDialogueBoxes::is_valid_id(id)) {
				_pc_add(r_problems, false, vformat(TTR("Dialogue box %s: IDs are UPPERCASE letters, digits and _ (scripts write \"& %s\")."), id, id.to_upper()), "database", boxes_file, where);
			} else if (seen.has(id)) {
				_pc_add(r_problems, false, vformat(TTR("Dialogue box %s is listed more than once; scripts use the first."), id), "database", boxes_file, where);
			}
			seen.push_back(id);
			const String image = _pc_string(row, "image").strip_edges();
			if (image.is_empty()) {
				continue;
			}
			if (_pc_missing(image) || !ResourceLoader::exists(image, "Texture2D")) {
				_pc_add(r_problems, false, vformat(TTR("Dialogue box %s: image %s is missing; the code-drawn box is used."), id, image), "database", boxes_file, where);
				continue;
			}
			const Ref<Texture2D> texture = ResourceLoader::load(image, "Texture2D");
			if (texture.is_null()) {
				continue;
			}
			const auto slice = [&](const char *p_key) {
				const Variant value = row.get(p_key, StudioDialogueBoxes::DEFAULT_SLICE);
				return (value.get_type() == Variant::INT || value.get_type() == Variant::FLOAT) ? double(value) : double(StudioDialogueBoxes::DEFAULT_SLICE);
			};
			if (slice("slice_left") + slice("slice_right") >= texture->get_width() || slice("slice_top") + slice("slice_bottom") >= texture->get_height()) {
				_pc_add(r_problems, false, vformat(TTR("Dialogue box %s: its slices don't fit the %dx%d image, so it can't stretch cleanly."), id, texture->get_width(), texture->get_height()), "database", boxes_file, where);
			}
		}
	}
	Dictionary cutscenes;
	if (FileAccess::exists("res://data/cutscenes.json") && _pc_read("res://data/cutscenes.json", cutscenes, error)) {
		const Array rows = _pc_array(cutscenes, "cutscenes");
		for (int i = 0; i < rows.size(); i++) {
			const String video = rows[i].get_type() == Variant::DICTIONARY ? _pc_string(rows[i], "path") : String();
			if (_pc_missing(video)) {
				_pc_add(r_problems, false, vformat(TTR("Cutscene settings for %s, which is missing."), video), "cutscenes", "res://data/cutscenes.json");
			}
		}
	}
	const String start = StudioAreas::get_start();
	if (!start.is_empty() && !FileAccess::exists(start)) {
		_pc_add(r_problems, false, vformat(TTR("The starting spawn %s is missing; New Game begins at the first area instead. Right-click a scene or map and choose Set as Starting Spawn."), start), "database", "res://data/config.json");
	}
	// Files in res://data that can't be read at all.
	for (const String &path : _pc_files("res://data", "json")) {
		Dictionary data;
		if (!_pc_read(path, data, error)) {
			_pc_add(r_problems, true, vformat(TTR("%s can't be read (%s)."), path.get_file(), error), path.get_file() == "characters.json" ? "characters" : "database", path);
		}
	}
}

Array StudioProblemChecker::scan_area(const String &p_path) {
	Array characters;
	Dictionary data;
	String error;
	if (FileAccess::exists("res://data/characters.json") && _pc_read("res://data/characters.json", data, error)) {
		characters = _pc_array(data, "characters");
	}
	Array found;
	_scan_areas(found, StudioDatabasePage::list_ids(StudioDatabasePage::REG_FLAGS), StudioDatabasePage::list_ids(StudioDatabasePage::REG_PROPS), StudioNpc::list_pools(), characters, p_path);
	Array result;
	for (int i = 0; i < found.size(); i++) {
		if (String(Dictionary(found[i])["path"]) == p_path) {
			result.push_back(found[i]);
		}
	}
	return result;
}

Array StudioProblemChecker::scan() {
	Array result;
	Array characters;
	Dictionary data;
	String error;
	if (FileAccess::exists("res://data/characters.json") && _pc_read("res://data/characters.json", data, error)) {
		characters = _pc_array(data, "characters");
	}
	const PackedStringArray switches = StudioDatabasePage::list_ids(StudioDatabasePage::REG_FLAGS);
	const PackedStringArray library = StudioDatabasePage::list_ids(StudioDatabasePage::REG_PROPS);
	const PackedStringArray pools = StudioNpc::list_pools();
	// Every light and god ray ID in any scene or map, for Set Light / Ray.
	PackedStringArray light_ids;
	const char *area_dirs[] = { "res://scenes", "res://maps" };
	const char *fx_keys[] = { "lights", "god_rays" };
	for (const char *dir : area_dirs) {
		for (const String &path : _pc_files(dir, "json")) {
			Dictionary area;
			String area_error;
			if (!_pc_read(path, area, area_error)) {
				continue;
			}
			for (const char *key : fx_keys) {
				const Array fx = _pc_array(area, key);
				for (int i = 0; i < fx.size(); i++) {
					const String id = fx[i].get_type() == Variant::DICTIONARY ? _pc_string(fx[i], "id") : String();
					if (!id.is_empty() && !light_ids.has(id)) {
						light_ids.push_back(id);
					}
				}
			}
		}
	}
	_scan_areas(result, switches, library, pools, characters);
	_scan_events(result, switches, light_ids, characters);
	_scan_dialogue(result, characters, switches);
	_scan_data(result, characters);
	if (StudioRmSystems::is_available()) { // rm-studio only: rm_expeditions.json areas, rm_trio_config.json characters.
		StudioRmEvents::scan_data(result, characters);
	}
	return result;
}

// ---------------------------------------------------------------------------
// Chapter Manifest & Notes Index (Stage 4D Part 2).

// The NN of <installment>_ch<NN>_..., or -1.
static int _pc_chapter_of(const String &p_id) {
	const int at = p_id.find("_ch");
	if (at < 0 || at + 5 > p_id.length()) {
		return -1;
	}
	const String digits = p_id.substr(at + 3, 2);
	return digits.is_valid_int() ? digits.to_int() : -1;
}

static void _pc_manifest_add(Array &r_rows, int p_chapter, const String &p_kind, const String &p_text, const String &p_detail, const Dictionary &p_target) {
	Dictionary row;
	row["chapter"] = p_chapter;
	row["kind"] = p_kind;
	row["text"] = p_text;
	row["detail"] = p_detail;
	row["target"] = p_target;
	r_rows.push_back(row);
}

static Dictionary _pc_target(const String &p_tab, const String &p_path) {
	Dictionary target;
	target["tab"] = p_tab;
	target["path"] = p_path;
	return target;
}

Array StudioProblemChecker::build_manifest() {
	Array rows;
	// Scenes and maps: their "chapter", else the chapter in their ID.
	const char *dirs[] = { "res://scenes", "res://maps" };
	for (int k = 0; k < 2; k++) {
		for (const String &path : _pc_files(dirs[k], "json")) {
			Dictionary data;
			String error;
			if (!_pc_read(path, data, error)) {
				continue;
			}
			const String id = data.has("id") ? _pc_string(data, "id") : path.get_file().get_basename();
			const Variant chapter_value = data.get("chapter", Variant());
			const int chapter = (chapter_value.get_type() == Variant::INT || chapter_value.get_type() == Variant::FLOAT) ? int(chapter_value) : _pc_chapter_of(id);
			const String title = _pc_string(data, "title");
			int autoruns = 0;
			const Array triggers = _pc_array(data, "triggers");
			for (int i = 0; i < triggers.size(); i++) {
				autoruns += (triggers[i].get_type() == Variant::DICTIONARY && _pc_string(triggers[i], "type") == "auto") ? 1 : 0;
			}
			const String detail = vformat(TTR("%d doors, %d triggers (%d autorun), %d lights, %d god rays"), _pc_array(data, "exits").size(), triggers.size(), autoruns, _pc_array(data, "lights").size(), _pc_array(data, "god_rays").size());
			_pc_manifest_add(rows, chapter, k == 0 ? TTR("Scene") : TTR("Map"), title.is_empty() ? id : vformat("%s  (%s)", title, id), detail, _pc_target(k == 0 ? "story" : "maps", path));
		}
	}
	// Events, with their notes and comments in the notes index.
	for (const String &path : _pc_files("res://events", "json")) {
		Dictionary data;
		String error;
		if (!_pc_read(path, data, error)) {
			continue;
		}
		const String id = path.get_file().get_basename();
		const int chapter = _pc_chapter_of(id);
		const String title = _pc_string(data, "title");
		const Array commands = _pc_array(data, "commands");
		_pc_manifest_add(rows, chapter, TTR("Event"), title.is_empty() ? id : vformat("%s  (%s)", title, id), vformat(TTR("%d commands"), commands.size()), _pc_target("events", path));
		const String notes = _pc_string(data, "notes");
		if (!notes.is_empty()) {
			_pc_manifest_add(rows, chapter, TTR("Note"), notes, vformat(TTR("Event %s"), id), _pc_target("events", path));
		}
		for (int i = 0; i < commands.size(); i++) {
			if (commands[i].get_type() == Variant::DICTIONARY && _pc_string(commands[i], "cmd") == "comment") {
				Dictionary target = _pc_target("events", path);
				target["command"] = i;
				_pc_manifest_add(rows, chapter, TTR("Note"), _pc_string(commands[i], "text").get_slicec('\n', 0), vformat(TTR("Event %s, row %d"), id, i + 1), target);
			}
		}
	}
	// Dialogues: the chapter from their ID or file name; "# Note:" lines and @Header sections indexed.
	const Array dialogues = StudioDialogueEditor::list_dialogues();
	for (int d = 0; d < dialogues.size(); d++) {
		const Dictionary entry = dialogues[d];
		const String path = _pc_string(entry, "path");
		const String title = _pc_string(entry, "title");
		const String id = _pc_string(entry, "id").is_empty() ? path.get_file().get_basename() : _pc_string(entry, "id");
		const int chapter = _pc_chapter_of(id) >= 0 ? _pc_chapter_of(id) : _pc_chapter_of(path.get_file().get_basename());
		const Array script = _pc_array(entry, "script");
		Dictionary target = _pc_target("dialogue", path);
		target["line"] = -1;
		int sections = 0;
		int spoken = 0;
		for (int i = 0; i < script.size(); i++) {
			const String line = script[i].get_type() == Variant::STRING ? String(script[i]).strip_edges() : String();
			if (line.begins_with("@ ")) {
				sections++;
			} else if (!line.is_empty() && !line.begins_with("#") && !line.begins_with("@") && line.find(":") > 0) {
				spoken++;
			}
			if (line.begins_with("#")) {
				const String body = line.substr(1).strip_edges();
				if (body.to_lower().begins_with("note:") || body.to_lower().begins_with("note ")) {
					Dictionary note_target = target.duplicate();
					note_target["line"] = i;
					_pc_manifest_add(rows, chapter, TTR("Note"), body.substr(5).strip_edges(), vformat(TTR("%s, line %d"), title, i + 1), note_target);
				}
			}
		}
		_pc_manifest_add(rows, chapter, TTR("Dialogue"), title, vformat(TTR("%d sections, %d spoken lines"), sections, spoken), target);
		const String notes = _pc_string(entry, "notes");
		if (!notes.is_empty()) {
			_pc_manifest_add(rows, chapter, TTR("Note"), notes.get_slicec('\n', 0), vformat(TTR("Dialogue %s"), title), target);
		}
	}
	return rows;
}

void StudioProblemChecker::_rebuild_manifest() {
	const Array rows = build_manifest();
	manifest_tree->clear();
	manifest_targets.clear();
	TreeItem *root = manifest_tree->create_item();
	// Chapters in order (no chapter last), each with its areas, events, dialogues, then notes.
	PackedInt32Array chapters;
	for (int i = 0; i < rows.size(); i++) {
		const int chapter = Dictionary(rows[i])["chapter"];
		if (!chapters.has(chapter)) {
			chapters.push_back(chapter);
		}
	}
	chapters.sort();
	if (chapters.size() > 0 && chapters[0] < 0) {
		chapters.remove_at(0);
		chapters.push_back(-1);
	}
	int notes = 0;
	for (int chapter : chapters) {
		TreeItem *chapter_item = manifest_tree->create_item(root);
		chapter_item->set_text(0, chapter < 0 ? TTR("No chapter") : vformat(TTR("Chapter %02d"), chapter));
		chapter_item->set_selectable(0, false);
		chapter_item->set_selectable(1, false);
		chapter_item->set_selectable(2, false);
		TreeItem *notes_item = nullptr;
		for (int pass = 0; pass < 2; pass++) {
			for (int i = 0; i < rows.size(); i++) {
				const Dictionary row = rows[i];
				const bool is_note = String(row["kind"]) == TTR("Note");
				if (int(row["chapter"]) != chapter || is_note != (pass == 1)) {
					continue;
				}
				TreeItem *parent = chapter_item;
				if (is_note) {
					if (!notes_item) {
						notes_item = manifest_tree->create_item(chapter_item);
						notes_item->set_text(0, TTR("Notes Index"));
						notes_item->set_selectable(0, false);
						notes_item->set_selectable(1, false);
						notes_item->set_selectable(2, false);
					}
					parent = notes_item;
					notes++;
				}
				TreeItem *item = manifest_tree->create_item(parent);
				item->set_text(0, row["kind"]);
				item->set_text(1, row["text"]);
				item->set_text(2, row["detail"]);
				item->set_tooltip_text(1, TTR("Double-click to show it."));
				item->set_metadata(0, manifest_targets.size());
				manifest_targets.push_back(row["target"]);
			}
		}
	}
	manifest_label->set_text(rows.is_empty() ? TTR("Nothing to list yet.") : vformat(TTR("%d chapters, %d entries, %d notes. Double-click one to show it."), chapters.size(), rows.size() - notes, notes));
}

void StudioProblemChecker::_manifest_activated() {
	TreeItem *item = manifest_tree->get_selected();
	if (!item || item->get_metadata(0).get_type() != Variant::INT) {
		return;
	}
	const int index = item->get_metadata(0);
	if (index >= 0 && index < manifest_targets.size()) {
		callable_mp(this, &StudioProblemChecker::_reveal_target).call_deferred(Dictionary(manifest_targets[index]));
	}
}

void StudioProblemChecker::_reveal_target(const Dictionary &p_target) {
	if (reveal_callback.is_valid()) {
		reveal_callback.call(p_target);
	}
}

int StudioProblemChecker::rescan() {
	problems = scan();
	_rebuild_tree();
	_rebuild_manifest();
	return problems.size();
}

int StudioProblemChecker::get_error_count() const {
	int count = 0;
	for (int i = 0; i < problems.size(); i++) {
		count += String(Dictionary(problems[i])["severity"]) == "error" ? 1 : 0;
	}
	return count;
}

void StudioProblemChecker::set_reveal_callback(const Callable &p_callback) {
	reveal_callback = p_callback;
}

// Errors first, then warnings.
void StudioProblemChecker::_rebuild_tree() {
	problem_tree->clear();
	TreeItem *root = problem_tree->create_item();
	const int errors = get_error_count();
	for (int pass = 0; pass < 2; pass++) {
		for (int i = 0; i < problems.size(); i++) {
			const Dictionary problem = problems[i];
			const bool error = String(problem["severity"]) == "error";
			if (error != (pass == 0)) {
				continue;
			}
			TreeItem *item = problem_tree->create_item(root);
			item->set_text(0, error ? TTR("Error") : TTR("Warning"));
			item->set_custom_color(0, error ? Color(1.0, 0.4, 0.4) : Color(1.0, 0.85, 0.35));
			item->set_text(1, problem["message"]);
			item->set_text(2, String(problem["path"]).get_file());
			item->set_tooltip_text(1, TTR("Double-click to show it."));
			item->set_metadata(0, i);
		}
	}
	summary_label->set_text(problems.is_empty() ? TTR("No problems found.") : vformat(TTR("%d errors, %d warnings. Double-click one to show it."), errors, problems.size() - errors));
}

void StudioProblemChecker::_item_activated() {
	TreeItem *item = problem_tree->get_selected();
	if (!item || !reveal_callback.is_valid()) {
		return;
	}
	if (item->get_metadata(0).get_type() != Variant::INT) {
		return;
	}
	callable_mp(this, &StudioProblemChecker::_reveal_index).call_deferred(int(item->get_metadata(0)));
}

void StudioProblemChecker::_reveal_index(int p_index) {
	if (reveal_callback.is_valid() && p_index >= 0 && p_index < problems.size()) {
		reveal_callback.call(problems[p_index]);
	}
}

void StudioProblemChecker::_custom_action(const StringName &p_action) {
	if (p_action == SNAME("rescan")) {
		rescan();
	}
}

// Self-connections wait for the tree: during the constructor this class isn't in ClassDB yet.
void StudioProblemChecker::_notification(int p_what) {
	if (p_what == NOTIFICATION_ENTER_TREE) {
		const Callable action_callback = callable_mp(this, &StudioProblemChecker::_custom_action);
		if (!is_connected(SNAME("custom_action"), action_callback)) {
			connect(SNAME("custom_action"), action_callback);
		}
	}
}

StudioProblemChecker::StudioProblemChecker() {
	set_title(TTRC("Problems"));
	set_ok_button_text(TTRC("Close"));
	set_exclusive(false); // The tabs stay usable while fixing problems.
	add_button(TTRC("Rescan"), true, "rescan");

	tabs = memnew(TabContainer);
	add_child(tabs);
	VBoxContainer *body = memnew(VBoxContainer);
	tabs->add_child(body);
	tabs->set_tab_title(0, TTRC("Problems"));
	summary_label = memnew(Label);
	body->add_child(summary_label);
	problem_tree = memnew(Tree);
	problem_tree->set_columns(3);
	problem_tree->set_hide_root(true);
	problem_tree->set_select_mode(Tree::SELECT_ROW);
	problem_tree->set_column_expand(0, false);
	problem_tree->set_column_custom_minimum_width(0, 80 * EDSCALE);
	problem_tree->set_column_expand(1, true);
	problem_tree->set_column_expand(2, false);
	problem_tree->set_column_custom_minimum_width(2, 180 * EDSCALE);
	problem_tree->set_custom_minimum_size(Size2(820, 420) * EDSCALE);
	problem_tree->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	problem_tree->connect("item_activated", callable_mp(this, &StudioProblemChecker::_item_activated));
	body->add_child(problem_tree);

	// Stage 4D Part 2: Chapter Manifest & Notes Index.
	VBoxContainer *manifest_body = memnew(VBoxContainer);
	tabs->add_child(manifest_body);
	tabs->set_tab_title(1, TTRC("Chapter Manifest"));
	manifest_label = memnew(Label);
	manifest_body->add_child(manifest_label);
	manifest_tree = memnew(Tree);
	manifest_tree->set_columns(3);
	manifest_tree->set_hide_root(true);
	manifest_tree->set_select_mode(Tree::SELECT_ROW);
	manifest_tree->set_column_expand(0, false);
	manifest_tree->set_column_custom_minimum_width(0, 120 * EDSCALE);
	manifest_tree->set_column_expand(1, true);
	manifest_tree->set_column_expand(2, true);
	manifest_tree->set_custom_minimum_size(Size2(820, 420) * EDSCALE);
	manifest_tree->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	manifest_tree->connect("item_activated", callable_mp(this, &StudioProblemChecker::_manifest_activated));
	manifest_body->add_child(manifest_tree);
}
