/**************************************************************************/
/*  studio_play_page.cpp                                                  */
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

#include "studio_play_page.h"

#include "editor/plugins/studio_sprite_outline.h"

#include "editor/plugins/studio_scene3d_builder.h"

#include "core/input/input.h"
#include "core/input/input_event.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/os/time.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "core/io/resource_loader.h"
#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "editor/plugins/studio_balloons.h"
#include "editor/plugins/studio_cutscenes_page.h"
#include "editor/plugins/studio_database_page.h"
#include "editor/plugins/studio_dialogue_boxes.h"
#include "editor/plugins/studio_rm_glossy_screen.h" // rm-studio only.
#include "editor/plugins/studio_ui_fx.h"
#include "editor/plugins/studio_dialogue_editor.h"
#include "editor/plugins/studio_editor_plugin.h" // StudioUI, StudioDoors.
#include "editor/plugins/studio_god_rays.h"
#include "editor/plugins/studio_npc_generator.h" // StudioNpc: presets for ambience walkers and prop NPCs.
#include "editor/plugins/studio_prop_pages.h"
#include "editor/plugins/studio_prop_viewport.h"
#include "editor/plugins/studio_rm_events.h" // rm-studio only.
#include "editor/plugins/studio_rm_gizmos.h" // rm-studio only: inline rm_cmd on triggers.
#include "editor/plugins/studio_screen_layer.h"
#include "editor/plugins/studio_canvas_fx.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/light_3d.h"
#include "editor/plugins/studio_prop_builder.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/node_3d.h"
#include "scene/3d/sprite_3d.h"
#include "scene/resources/material.h"
#include "editor/themes/editor_scale.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/gui/aspect_ratio_container.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/control.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/item_list.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/text_edit.h"
#include "scene/gui/label.h"
#include "scene/gui/option_button.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/rich_text_label.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/separator.h"
#include "scene/gui/split_container.h"
#include "scene/gui/texture_rect.h"
#include "scene/gui/video_stream_player.h"
#include "scene/main/timer.h"
#include "scene/resources/style_box.h"
#include "scene/resources/style_box_flat.h"
#include "scene/scene_string_names.h"
#include "scene/resources/video_stream.h"
#include "servers/audio/audio_stream.h"

static constexpr const char *SCENES_DIR = "res://scenes";
static constexpr const char *MAPS_DIR = "res://maps";
static constexpr const char *MUSIC_DIR = "res://music";
static constexpr const char *CHARACTERS_PATH = "res://data/characters.json";
static constexpr const char *FLAGS_PATH = "res://data/flags.json";
static constexpr const char *EVENTS_DIR = "res://events";
static constexpr int MAX_EVENT_DEPTH = 16; // Common events calling common events.
static constexpr int EVENT_COMMANDS_PER_FRAME = 500; // Guards against an event that never waits.
static constexpr real_t MOVE_SPEEDS[] = { 0.25, 0.5, 1.0, 1.5, 2.0, 3.0 }; // `move` speed 1-6, times walking speed.
// Milestone 3, 3D areas: the player's footprint and height (see StudioScene3D::probe_walk for the step and
// slope limits), the falling acceleration, the longest single walking step, and how fast the follow camera
// catches up. (The walking speed is the area's walk_speed, 4.2 m/s by default.)
static constexpr real_t FOOT_RADIUS_3D = StudioScene3D::WALK_FOOT_RADIUS;
static constexpr real_t BODY_HEIGHT_3D = StudioScene3D::WALK_BODY_HEIGHT;
static constexpr real_t FALL_GRAVITY_3D = real_t(20.0);
static constexpr real_t WALK_SUBSTEP_3D = real_t(0.1);
static constexpr real_t FOLLOW_SMOOTHING_3D = real_t(6.0);
static constexpr real_t TAG_CAMERA_SECONDS_3D = real_t(0.5); // Dialogue [CAMERA: zoom / reset] in 3D.

// Mood presets, as in the Story tab: amounts for vignette, fog, dust, rain, color_grade and glow.
static constexpr const char *PLAY_MOOD_EFFECTS[] = { "vignette", "fog", "dust", "rain", "color_grade", "glow" };
struct PlayMoodPreset {
	const char *key;
	float amounts[6];
	Color tint;
};
static const PlayMoodPreset PLAY_MOOD_PRESETS[] = {
	{ "neutral", { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f }, Color(1, 1, 1) },
	{ "warm_evening", { 0.35f, 0.0f, 0.3f, 0.0f, 0.6f, 0.4f }, Color(1.0, 0.6, 0.3) },
	{ "sterile_white", { 0.15f, 0.2f, 0.0f, 0.0f, 0.5f, 0.6f }, Color(0.85, 0.95, 1.0) },
	{ "cold_blizzard", { 0.5f, 0.6f, 0.5f, 0.0f, 0.7f, 0.2f }, Color(0.6, 0.75, 1.0) },
};

static Color _preset_tint(const String &p_preset) {
	for (const PlayMoodPreset &preset : PLAY_MOOD_PRESETS) {
		if (p_preset == preset.key) {
			return preset.tint;
		}
	}
	return Color(1, 1, 1);
}

static const Vector2 SCENE_VIEW = Vector2(1920, 1080); // One sidescroller screen, in scene pixels.
static const Vector2 MAP_VIEW_TILES = Vector2(16, 9); // The top-down view shows 16 x 9 tiles.
static constexpr real_t SCENE_SPEED = 420; // Pixels per second.
static constexpr real_t MAP_SPEED_TILES = 4.5; // Tiles per second.
static constexpr real_t FADE_TIME = 0.35; // Seconds for each half of an area change.
static constexpr real_t SHAKE_TIME = 0.4;
static constexpr real_t CAMERA_EASE = 8.0; // Higher is snappier.
static constexpr real_t ZOOM_RATE = 1.5; // Zoom-factor change per second.
static constexpr int PREVIEW_FPS = 60; // [WAITn] counts frames at this rate.
static constexpr int AUTO_DELAY_FRAMES = 30;
static constexpr int MAX_LOG_LINES = 200; // The log scrolls, so it can keep a whole playtest.
static constexpr real_t PLACEHOLDER_TIME = 1.5; // Seconds a skipped dialogue's "Plays Here" box shows.
static constexpr int DEFAULT_PORTRAIT_COLUMNS = 4; // MZ face sheets; each record can set its own grid.
static constexpr int DEFAULT_PORTRAIT_ROWS = 2;
static constexpr int PORTRAIT_CELL = 144;
static constexpr int SPEED_FRAMES[] = { 8, 4, 2, 1, 1 }; // [TEXT_SPEED1] to [TEXT_SPEED5].
static constexpr int SPEED_CHARS[] = { 1, 1, 1, 1, 2 };
static constexpr int DEFAULT_SPEED = 3;

// Reading values from parsed JSON. The Play tab never writes files, so it reads leniently with defaults.
static int _get_int(const Dictionary &p_dict, const String &p_key, int p_default) {
	const Variant value = p_dict.get(p_key, p_default);
	return (value.get_type() == Variant::INT || value.get_type() == Variant::FLOAT) ? int(value) : p_default;
}

static double _get_float(const Dictionary &p_dict, const String &p_key, double p_default) {
	const Variant value = p_dict.get(p_key, p_default);
	return (value.get_type() == Variant::INT || value.get_type() == Variant::FLOAT) ? double(value) : p_default;
}

static bool _get_bool(const Dictionary &p_dict, const String &p_key, bool p_default) {
	const Variant value = p_dict.get(p_key, p_default);
	return value.get_type() == Variant::BOOL ? bool(value) : p_default;
}

static String _get_string(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, String());
	return value.get_type() == Variant::STRING ? String(value) : String();
}

static Array _get_array(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, Array());
	return value.get_type() == Variant::ARRAY ? Array(value) : Array();
}

static Dictionary _get_dict(const Dictionary &p_dict, const String &p_key) {
	const Variant value = p_dict.get(p_key, Dictionary());
	return value.get_type() == Variant::DICTIONARY ? Dictionary(value) : Dictionary();
}

static bool _read_json_dict(const String &p_path, Dictionary &r_data) {
	if (!FileAccess::exists(p_path)) {
		return false;
	}
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(FileAccess::get_file_as_string(p_path)) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		return false;
	}
	r_data = json->get_data();
	return true;
}

static Ref<Texture2D> _load_texture(const String &p_path) {
	if (p_path.is_empty() || !ResourceLoader::exists(p_path, "Texture2D")) {
		return Ref<Texture2D>();
	}
	return ResourceLoader::load(p_path, "Texture2D");
}

static Ref<AudioStream> _load_audio(const String &p_path) {
	Ref<AudioStream> stream;
	if (!p_path.is_empty() && ResourceLoader::exists(p_path, "AudioStream")) {
		stream = ResourceLoader::load(p_path, "AudioStream");
	}
	return stream;
}

// "track.ogg" means res://music/track.ogg; a full res:// path is used as written.
static String _res_path(const String &p_path, const String &p_dir) {
	const String path = p_path.strip_edges();
	return (path.is_empty() || path.begins_with("res://")) ? path : String(p_dir).path_join(path);
}

// Cells an animation plays: its `frames` list if set, otherwise `frame_count` cells from `row` and `start_frame`.
static Vector<int> _get_animation_cells(const Dictionary &p_animation, int p_columns) {
	Vector<int> cells;
	const Array frames = _get_array(p_animation, "frames");
	if (!frames.is_empty()) {
		for (int i = 0; i < frames.size(); i++) {
			cells.push_back(frames[i]);
		}
		return cells;
	}
	const int first = _get_int(p_animation, "row", 0) * p_columns + _get_int(p_animation, "start_frame", 0);
	for (int i = 0; i < MAX(1, _get_int(p_animation, "frame_count", 1)); i++) {
		cells.push_back(first + i);
	}
	return cells;
}

// A map's tile layers. Maps saved before Stage 3C.5 have a single "ground" grid instead.
static Array _get_map_layers(const Dictionary &p_map) {
	const Array layers = _get_array(p_map, "layers");
	if (!layers.is_empty() || !p_map.has("ground")) {
		return layers;
	}
	Dictionary ground;
	ground["name"] = "Ground";
	ground["visible"] = true;
	ground["tiles"] = _get_array(p_map, "ground");
	Array legacy;
	legacy.push_back(ground);
	return legacy;
}

static int _grid_value(const Array &p_grid, int p_x, int p_y, int p_default) {
	if (p_y < 0 || p_y >= p_grid.size() || p_grid[p_y].get_type() != Variant::ARRAY) {
		return p_default;
	}
	const Array row = p_grid[p_y];
	if (p_x < 0 || p_x >= row.size()) {
		return p_default;
	}
	const Variant cell = row[p_x];
	return (cell.get_type() == Variant::INT || cell.get_type() == Variant::FLOAT) ? int(cell) : p_default;
}

// Event block structure: blocks are written flat (if ... else ... end, choice ... when ... end).
static String _event_cmd(const Array &p_commands, int p_index) {
	if (p_index < 0 || p_index >= p_commands.size() || p_commands[p_index].get_type() != Variant::DICTIONARY) {
		return String();
	}
	return _get_string(p_commands[p_index], "cmd");
}

static bool _is_event_block_head(const String &p_cmd) {
	return StudioRmEvents::is_if_head(p_cmd) || p_cmd == "choice" || p_cmd == "random_branch"; // rm-studio only: is_if_head() adds rm_if_condition.
}

// The "end" closing the block that starts at p_head, or the list's end if it's missing.
static int _event_block_end(const Array &p_commands, int p_head) {
	int depth = 0;
	for (int i = p_head + 1; i < p_commands.size(); i++) {
		const String cmd = _event_cmd(p_commands, i);
		if (_is_event_block_head(cmd)) {
			depth++;
		} else if (cmd == "end") {
			if (depth == 0) {
				return i;
			}
			depth--;
		}
	}
	return p_commands.size();
}

// The block head an else / when / end row belongs to, or -1.
static int _event_find_head(const Array &p_commands, int p_branch) {
	int depth = 0;
	for (int i = p_branch - 1; i >= 0; i--) {
		const String cmd = _event_cmd(p_commands, i);
		if (cmd == "end") {
			depth++;
		} else if (_is_event_block_head(cmd)) {
			if (depth == 0) {
				return i;
			}
			depth--;
		}
	}
	return -1;
}

// The top-level branch row of the block at p_head: its "else", or the "when" with p_when_index. -1 if none.
static int _event_find_branch(const Array &p_commands, int p_head, const String &p_cmd, int p_when_index) {
	const int end = _event_block_end(p_commands, p_head);
	int depth = 0;
	for (int i = p_head + 1; i < end; i++) {
		const String cmd = _event_cmd(p_commands, i);
		if (_is_event_block_head(cmd)) {
			depth++;
		} else if (cmd == "end") {
			depth--;
		} else if (depth == 0 && cmd == p_cmd && (p_cmd != "when" || _get_int(p_commands[i], "index", -1) == p_when_index)) {
			return i;
		}
	}
	return -1;
}

// Dialogue script parsing (same rules as Story > Dialogue Script).
static bool _is_section_header(const String &p_line) {
	return p_line.begins_with("@ ");
}

static bool _parse_flag_assignment(const String &p_text, const String &p_operator, String &r_flag, bool &r_value) {
	const int at = p_text.find(p_operator);
	if (at <= 0) {
		return false;
	}
	r_flag = p_text.substr(0, at).strip_edges();
	const String value = p_text.substr(at + p_operator.length()).strip_edges().to_lower();
	r_value = value == "true";
	return (value == "true" || value == "false") && !r_flag.is_empty() && !r_flag.contains(" ");
}

static bool _parse_choice(const String &p_line, Dictionary &r_choice) {
	const int open = p_line.find("\"");
	const int close = open >= 0 ? p_line.find("\"", open + 1) : -1;
	if (close < 0) {
		return false;
	}
	r_choice["label"] = p_line.substr(open + 1, close - open - 1);
	r_choice["flag"] = String();
	r_choice["value"] = false;
	const String rest = p_line.substr(close + 1).strip_edges();
	if (rest.is_empty()) {
		return true;
	}
	if (!rest.begins_with("->")) {
		return false;
	}
	const String action = rest.substr(2).strip_edges();
	String flag;
	bool value = false;
	if (!action.begins_with("set ") || !_parse_flag_assignment(action.substr(4), "=", flag, value)) {
		return false;
	}
	r_choice["flag"] = flag;
	r_choice["value"] = value;
	return true;
}

static void _split_dialogue_line(const String &p_line, String &r_speaker, String &r_expression, String &r_text) {
	r_speaker = String();
	r_expression = String();
	r_text = p_line;
	int depth = 0;
	for (int i = 0; i < p_line.length(); i++) {
		const char32_t c = p_line[i];
		if (c == '[') {
			depth++;
		} else if (c == ']') {
			depth = MAX(0, depth - 1);
		} else if (c == ':' && depth == 0) {
			const String prefix = p_line.substr(0, i).strip_edges();
			if (prefix.is_empty()) {
				return;
			}
			r_text = p_line.substr(i + 1).strip_edges();
			const int open = prefix.find("[");
			const int close = prefix.find("]", open + 1);
			if (open >= 0 && close > open) {
				r_speaker = prefix.substr(0, open).strip_edges();
				r_expression = prefix.substr(open + 1, close - open - 1).strip_edges();
			} else {
				r_speaker = prefix;
			}
			return;
		}
	}
}

// ---------------------------------------------------------------------------
// Project data and launch bar.

void StudioPlayPage::_load_project_data(bool p_rebuild_ui) {
	characters.clear();
	character_ids.clear();
	Dictionary data;
	if (_read_json_dict(CHARACTERS_PATH, data)) {
		const Array list = _get_array(data, "characters");
		for (int i = 0; i < list.size(); i++) {
			if (list[i].get_type() != Variant::DICTIONARY) {
				continue;
			}
			CharacterVisual visual;
			visual.record = list[i];
			const String id = _get_string(visual.record, "id");
			if (id.is_empty()) {
				continue;
			}
			visual.sprite = _load_texture(_get_string(visual.record, "sprite_sheet"));
			visual.rpg = _load_texture(_get_string(visual.record, "rpg_sprite_sheet"));
			visual.portrait = _load_texture(_get_string(visual.record, "portrait_sheet"));
			characters.insert(id, visual);
			character_ids.push_back(id);
		}
	}
	flag_defaults = Dictionary();
	counter_defaults = Dictionary();
	if (_read_json_dict(FLAGS_PATH, data)) {
		flag_defaults = _get_dict(data, "flags");
		counter_defaults = _get_dict(data, "counters");
	}
	if (!p_rebuild_ui) {
		return;
	}

	_rebuild_targets();
	_rebuild_flags();
}

void StudioPlayPage::_rebuild_targets() {
	const int previous = target_option->get_selected();
	const Dictionary previous_target = previous >= 0 && previous < start_targets.size() ? Dictionary(start_targets[previous]) : Dictionary();
	target_option->clear();
	start_targets = Array();
	const String start_path = StudioAreas::get_start();
	const char *dirs[] = { SCENES_DIR, MAPS_DIR };
	const char *kinds[] = { "scene", "map" };
	for (int k = 0; k < 2; k++) {
		if (!DirAccess::dir_exists_absolute(dirs[k])) {
			continue;
		}
		PackedStringArray files = DirAccess::get_files_at(dirs[k]);
		files.sort();
		for (const String &file : files) {
			if (file.get_extension().to_lower() != "json") {
				continue;
			}
			Dictionary target;
			target["kind"] = kinds[k];
			target["id"] = file.get_basename();
			start_targets.push_back(target);
			target_option->add_item(vformat(k == 0 ? TTR("Scene: %s") : TTR("Map: %s"), file.get_basename()));
			// The one picked here, else the starting spawn.
			const bool wanted = target_picked ? String(previous_target.get("kind", String())) == kinds[k] && String(previous_target.get("id", String())) == file.get_basename() : start_path == String(dirs[k]).path_join(file);
			if (wanted) {
				target_option->select(start_targets.size() - 1);
			}
		}
	}
	play_button->set_disabled(start_targets.is_empty());
	if (start_targets.is_empty()) {
		target_option->add_item(TTR("(no scenes or maps yet)"));
	}
	_rebuild_spawns();
}

void StudioPlayPage::_rebuild_spawns() {
	spawn_option->clear();
	const int index = target_option->get_selected();
	Dictionary data;
	if (index >= 0 && index < start_targets.size()) {
		const Dictionary target = start_targets[index];
		const String dir = String(target["kind"]) == "map" ? MAPS_DIR : SCENES_DIR;
		_read_json_dict(String(dir).path_join(String(target["id"]) + ".json"), data);
	}
	// Begin at the Player start, or at any of the area's doors (as if arriving through it).
	spawn_option->add_item(TTR("Player start"));
	spawn_option->set_item_metadata(-1, String());
	const Array exits = _get_array(data, "exits");
	for (int i = 0; i < exits.size(); i++) {
		const String id = exits[i].get_type() == Variant::DICTIONARY ? _get_string(exits[i], "id") : String();
		if (!id.is_empty()) {
			spawn_option->add_item(vformat(TTR("Door: %s"), id));
			spawn_option->set_item_metadata(-1, id);
		}
	}
	// Milestone 3: 3D areas keep their doors on exit triggers (door_id).
	const Array objects = StudioScene3D::is_3d(data) ? _get_array(data, "objects") : Array();
	for (int i = 0; i < objects.size(); i++) {
		if (objects[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary object = objects[i];
		const String door_id = _get_string(object, "door_id");
		if (_get_string(object, "kind") == "trigger_3d" && _get_string(object, "trigger_type") == "exit" && !door_id.is_empty()) {
			spawn_option->add_item(vformat(TTR("Door: %s"), door_id));
			spawn_option->set_item_metadata(-1, door_id);
		}
	}
}

void StudioPlayPage::_rebuild_flags() {
	for (CheckBox *check : flag_checks) {
		flag_box->remove_child(check);
		check->queue_free();
	}
	flag_checks.clear();
	const Array flags = flag_defaults.keys();
	for (int i = 0; i < flags.size(); i++) {
		CheckBox *check = memnew(CheckBox);
		check->set_text(flags[i]);
		check->set_pressed(bool(flag_defaults[flags[i]]));
		check->set_tooltip_text(vformat(TTR("Default (Database): %s"), bool(flag_defaults[flags[i]]) ? "ON" : "OFF"));
		flag_box->add_child(check);
		flag_checks.push_back(check);
	}
}

void StudioPlayPage::_target_selected(int p_index) {
	target_picked = true;
	_rebuild_spawns();
}

void StudioPlayPage::_reset_flags() {
	const Array flags = flag_defaults.keys();
	for (int i = 0; i < flags.size() && i < flag_checks.size(); i++) {
		flag_checks[i]->set_pressed(bool(flag_defaults[flags[i]]));
	}
}

// One short, color-coded line per playtest event (see STUDIO_SPEC.md, "Playtest decisions").
void StudioPlayPage::_log(const String &p_text, LogKind p_kind) {
	static const Color colors[] = {
		Color(0.78, 0.8, 0.84), // Info.
		Color(1.0, 0.84, 0.45), // Dialogue: gold.
		Color(1.0, 0.56, 0.48), // Switches, variables, items, quests: coral.
		Color(0.5, 0.78, 1.0), // Doors, triggers, areas, events: sky blue.
		Color(0.5, 0.95, 0.75), // Camera, mood, shaders, audio: mint.
		Color(1.0, 0.38, 0.38), // Problems: red.
	};
	log_lines.push_back(vformat("[color=#%s]%s[/color]", colors[p_kind].to_html(false), p_text.replace("[", "[lb]")));
	if (log_lines.size() > MAX_LOG_LINES) {
		log_lines.remove_at(0);
	}
	log_label->set_text(String("\n").join(log_lines)); // Scroll-follow keeps the newest line in view.
}

// ---------------------------------------------------------------------------
// Playtest.

void StudioPlayPage::_play_pressed() {
	const int index = target_option->get_selected();
	if (index < 0 || index >= start_targets.size()) {
		return;
	}
	StudioUiFx::play_sfx(StudioUiFx::SFX_PLAY_START);
	const Dictionary target = start_targets[index];
	const String begin_door = spawn_option->get_selected() >= 0 ? String(spawn_option->get_item_metadata(spawn_option->get_selected())) : String();

	// Switches start at their Database defaults, then the overrides ticked in the panel.
	Dictionary switches;
	PackedStringArray changed;
	const Array flags = flag_defaults.keys();
	for (int i = 0; i < flags.size() && i < flag_checks.size(); i++) {
		const bool value = flag_checks[i]->is_pressed();
		if (value != bool(flag_defaults[flags[i]])) {
			changed.push_back(vformat("%s = %s", String(flags[i]), value ? "ON" : "OFF"));
		}
		switches[flags[i]] = value;
	}
	_launch(target["kind"], target["id"], begin_door, String(), switches, Dictionary(), Dictionary(), changed.is_empty() ? TTR("Started with the default switches.") : vformat(TTR("Switch overrides: %s"), String(", ").join(changed)));
}

// Starts a playtest: switches and variables start at their Database defaults with p_switches and
// p_variables on top, and the player begins at p_door (or the Player start).
bool StudioPlayPage::_launch(const String &p_kind, const String &p_id, const String &p_door, const String &p_player, const Dictionary &p_switches, const Dictionary &p_variables, const Dictionary &p_items, const String &p_note, bool p_player_override) {
	_stop();
	_load_project_data(false); // Pick up sprite, portrait and voice edits; keep the launch choices.
	// Phase 2: the player is the first character until a Player Spawn, Swap Character Sprite or a save says otherwise.
	player_overridden = p_player_override;
	player_id = !p_player.is_empty() ? p_player : (character_ids.is_empty() ? String() : character_ids[0]);
	run_flags = flag_defaults.duplicate();
	run_flags.merge(p_switches, true);
	run_counters = counter_defaults.duplicate();
	run_counters.merge(p_variables, true);
	run_items = p_items.duplicate();
	run_quests = Dictionary();
	fired_triggers.clear();
	speed_multipliers.clear(); // Milestone 3 QoL: set_speed lasts for a playtest (and its saves).
	input_locked = false;
	zones_inside.clear();
	log_lines.clear();
	_log(p_note, LOG_STATE);

	playing = true; // 3D scenes and maps play too (Milestone 3 Part 2b): _enter_area() builds them.
	// Launch events (on_enter, then autorun) take their first steps now, before a frame is drawn, so an
	// opening fade or title image is there from the start. A loaded save arms neither.
	screen_layer->preload_images(EVENTS_DIR);
	screen_layer->begin_boot();
	if (!_enter_area(p_kind, p_id, p_door)) {
		_stop();
		return false;
	}
	if (event_stack.is_empty() && !dialogue_active) {
		if (mode == MODE_SCENE_3D) {
			_check_autorun_3d();
		} else {
			_check_autorun();
		}
	}
	const bool opened_by_screen = screen_layer->end_boot();
	// The usual fade in from black, unless a launch event already composed the screen.
	if (!opened_by_screen && fade_state == FADE_NONE) {
		fade_alpha = 1;
		fade_state = FADE_IN;
	}
	stop_button->set_disabled(false);
	play_button->set_text(TTR("Restart"));
	set_process(true);
	canvas->grab_focus();
	return true;
}

void StudioPlayPage::_stop_pressed() {
	_stop();
	_log(TTR("Stopped."));
}

void StudioPlayPage::_stop() {
	playing = false;
	set_process(false);
	event_stack.clear();
	event_wait = WAIT_NONE;
	event_choice_active = false;
	queued_triggers = Array();
	actors.clear();
	overheads.clear();
	screen_layer->reset(); // Images and screen fades last for a playtest.
	player_rest.clear();
	player_scripted = false;
	player_visible = true;
	player_passable = false;
	_reset_ambience();
	auto_armed.clear();
	light_blends.clear();
	for (int a = 0; a < 3; a++) {
		atmo_values[a] = 0;
		atmo_targets[a] = 0;
		atmo_rates[a] = 0;
	}
	arrived_door = String();
	screen_tint = Color(0, 0, 0, 0);
	screen_tint_target = screen_tint;
	flash_time = 0;
	music_fade_time = 0;
	story_fade_color = Color(0, 0, 0);
	cutscene_player->stop();
	cutscene_player->hide();
	video_transition = false;
	_end_dialogue();
	_clear_world_3d();
	has_pending_position_3d = false;
	resume_follow = false;
	mode = MODE_NONE;
	area = Dictionary();
	area_id = String();
	fade_state = FADE_NONE;
	fade_alpha = 0;
	story_fade = 0;
	story_fade_target = 0;
	shake_time = 0;
	current_music = String();
	music_player->stop();
	music_player->set_volume_db(0);
	sfx_player->stop();
	voice_player->stop();
	stop_button->set_disabled(true);
	play_button->set_text(TTR("Play"));
	status_label->set_text(TTR("Pick a start target, then press Play. Click the game view to control the player."));
	_redraw_layers();
}

// The area's Player start. Older files have spawns instead: the one named "start", else the first.
Dictionary StudioPlayPage::_get_area_start() const {
	const Dictionary start = _get_dict(area, "start");
	if (!start.is_empty()) {
		return start;
	}
	const Array spawns = _get_array(area, "spawns");
	Dictionary found;
	for (int i = 0; i < spawns.size(); i++) {
		if (spawns[i].get_type() == Variant::DICTIONARY && (found.is_empty() || _get_string(spawns[i], "id") == "start")) {
			found = spawns[i];
		}
	}
	return found;
}

// Door nameplates name the area a door leads into (Stage 4D).
void StudioPlayPage::_load_door_titles() {
	door_titles.clear();
	const Array all_areas = StudioDoors::list_areas();
	for (int i = 0; i < all_areas.size(); i++) {
		const Dictionary entry = all_areas[i];
		const String title = String(entry.get("title", String())).is_empty() ? String(entry.get("id", String())) : String(entry.get("title", String()));
		const PackedStringArray doors = entry.get("doors", PackedStringArray());
		for (const String &door : doors) {
			door_titles[door] = title;
		}
	}
}

// Swap Character Sprite gives an actor another character's look; the actor keeps its ID.
String StudioPlayPage::_visual_id(const String &p_who_key) const {
	if (p_who_key == "player") {
		return player_id;
	}
	const Actor *actor = actors.getptr(p_who_key);
	return actor && !actor->visual_id.is_empty() ? actor->visual_id : p_who_key;
}

// An (x, y) in the area's units as world pixels at the feet: scene pixels as written, map tiles to
// the bottom-center of that tile.
Vector2 StudioPlayPage::_area_point(int p_x, int p_y) const {
	if (mode == MODE_MAP) {
		return Vector2(p_x + 0.5, p_y + 1) * MAX(1, _get_int(area, "tile_size", 48));
	}
	return Vector2(p_x, p_y);
}

// Loads a scene or map and places the player at door p_door, or at the area's Player start when
// p_door is empty or not in the area (see STUDIO_SPEC.md, "Universal doors"). Returns false if the
// file can't be read.
bool StudioPlayPage::_enter_area(const String &p_kind, const String &p_id, const String &p_door) {
	const bool is_map = p_kind == "map";
	const String path = String(is_map ? MAPS_DIR : SCENES_DIR).path_join(p_id + ".json");
	Dictionary data;
	if (!_read_json_dict(path, data)) {
		_log(vformat(TTR("Can't open %s."), path), LOG_ERROR);
		return false;
	}
	_clear_world_3d(); // The previous area's 3D world, if it had one.
	const bool area_is_3d = StudioScene3D::is_3d(data);
	area = area_is_3d ? StudioScene3D::normalize(data) : data;
	area_id = p_id;
	area_kind = is_map ? "map" : "scene";
	mode = area_is_3d ? MODE_SCENE_3D : (is_map ? MODE_MAP : MODE_SCENE);
	zones_inside.clear();
	light_blends.clear();
	// Atmosphere starts at the area's own values; Set Atmosphere fades from there.
	atmo_values[0] = CLAMP(real_t(_get_float(area, "atmo_blur", 0)), real_t(0), real_t(1));
	atmo_values[1] = CLAMP(real_t(_get_float(area, "atmo_heat", 0)), real_t(0), real_t(1));
	atmo_values[2] = CLAMP(real_t(_get_float(area, "atmo_grain", 0)), real_t(0), real_t(1));
	for (int a = 0; a < 3; a++) {
		atmo_targets[a] = atmo_values[a];
		atmo_rates[a] = 0;
	}

	// Base framing from the area; dialogue zoom and focus start fresh in each area.
	base_zoom = CLAMP(real_t(_get_float(area, "camera_zoom", 1.0)), real_t(0.5), real_t(2.5));
	camera_offset = is_map ? Vector2(_get_int(area, "camera_offset_x", 0), _get_int(area, "camera_offset_y", 0)) : Vector2(0, _get_int(area, "camera_offset_y", 0));
	script_zoom = 1;
	script_zoom_target = 1;
	zoom_speed = ZOOM_RATE;
	camera_focus = "player";
	snap_camera = true;
	_init_mood(); // Event mood and shader changes last until the area changes.
	screen_tint = Color(0, 0, 0, 0);
	screen_tint_target = screen_tint;
	flash_time = 0;
	overheads.clear();
	player_rest.clear();
	player_scripted = false;
	player_visible = true;
	player_passable = false;
	_reset_ambience();
	_load_door_titles();
	if (area_is_3d) {
		return _enter_area_3d(p_kind, p_id, p_door);
	}
	has_pending_position_3d = false; // target_position only applies to 3D areas.

	// Placed cast become actors that events can move, hide and animate.
	actors.clear();
	const Array cast = _get_array(area, "characters");
	for (int i = 0; i < cast.size(); i++) {
		if (cast[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Actor actor;
		actor.feet = _area_point(_get_int(cast[i], "x", 0), _get_int(cast[i], "y", 0));
		actor.facing = _get_string(cast[i], "facing");
		actor.scale = is_map ? real_t(1) : CLAMP(real_t(_get_float(cast[i], "scale", 1.0)), real_t(0.25), real_t(4.0));
		actor.condition_switch = _get_string(cast[i], "condition_switch");
		actor.condition_on = _get_string(cast[i], "condition_state") != "off";
		actor.passable = _get_bool(cast[i], "passable", false);
		actors.insert(_get_string(cast[i], "character_id"), actor);
	}

	layer_textures.clear();
	prop_textures.clear();
	tileset.unref();
	// Props in scenes and maps. (Scene props used to be skipped here, so they never drew in the Play tab.)
	const Array props = _get_array(area, "props");
	for (int i = 0; i < props.size(); i++) {
		prop_textures.push_back(props[i].get_type() == Variant::DICTIONARY ? _load_texture(_get_string(props[i], "texture")) : Ref<Texture2D>());
	}
	prop_npc_presets = StudioNpc::load_presets(); // Prop NPCs and their State Pages' presets.
	npc_sheet_cache.clear();
	if (is_map) {
		tileset = _load_texture(_get_string(area, "tileset"));
	} else {
		const Array layers = _get_array(area, "layers");
		for (int i = 0; i < layers.size(); i++) {
			layer_textures.push_back(layers[i].get_type() == Variant::DICTIONARY ? _load_texture(_get_string(layers[i], "texture")) : Ref<Texture2D>());
		}
	}

	// Arrival priority: a linked door places the player at that door and ignores the Player start.
	// The start is used when play begins here or the player comes through an unlinked transfer.
	Dictionary door;
	const Array exits = _get_array(area, "exits");
	for (int i = 0; i < exits.size() && !p_door.is_empty(); i++) {
		if (exits[i].get_type() == Variant::DICTIONARY && _get_string(exits[i], "id") == p_door) {
			door = exits[i];
			break;
		}
	}
	if (!p_door.is_empty() && door.is_empty()) {
		_log(vformat(TTR("No door %s in %s; using the Player start."), p_door, p_id), LOG_ERROR);
	}
	const Dictionary start = _get_area_start();
	const Dictionary arrival = door.is_empty() ? start : door;
	arrived_door = door.is_empty() ? String() : p_door; // The door can't fire until the player steps out.
	if (is_map) {
		const Vector2i cell = arrival.is_empty() ? Vector2i(_get_int(area, "width", 50) / 2, _get_int(area, "height", 50) / 2) : Vector2i(_get_int(arrival, "x", 0), _get_int(arrival, "y", 0));
		player_position = _area_point(cell.x, cell.y);
		const String start_facing = _get_string(start, "facing");
		facing = door.is_empty() ? (start_facing.is_empty() ? String("down") : start_facing) : (facing == "left" || facing == "right" || facing == "up" || facing == "down" ? facing : String("down"));
	} else {
		const int floor_y = _get_int(area, "floor_y", 860);
		player_position = arrival.is_empty() ? Vector2(240, floor_y) : Vector2(_get_int(arrival, "x", 240), _get_int(arrival, "y", floor_y));
		facing = facing == "left" ? String("left") : String("right");
	}

	// Music: an empty "music" keeps the previous area's track playing.
	const String music = _get_string(area, "music");
	if (!music.is_empty()) {
		_play_music(_res_path(music, MUSIC_DIR));
	}
	status_label->set_text(vformat(TTR("Playing %s %s. Move: %s. Interact / advance: E, Enter or Space. Esc stops."), is_map ? TTR("map") : TTR("scene"), p_id, is_map ? TTR("WASD or arrows") : TTR("A / D or Left / Right")));
	_log(vformat(TTR("Entered %s (%s)"), p_id, door.is_empty() ? TTR("Player start") : p_door), LOG_WORLD);

	// The first on_enter trigger that can run starts its event now. Entered from inside an event (a
	// change_area command), they wait until that event finishes.
	const Array triggers = suppress_on_enter ? Array() : _get_array(area, "triggers");
	for (int i = 0; i < triggers.size(); i++) {
		if (triggers[i].get_type() != Variant::DICTIONARY || _get_string(triggers[i], "type") != "on_enter" || !_condition_met(triggers[i])) {
			continue;
		}
		if (!event_stack.is_empty()) {
			queued_triggers.push_back(triggers[i]);
		} else if (!dialogue_active) {
			_fire_trigger(triggers[i], false);
		}
	}
	// Autorun triggers (Stage 4D Part 2) are armed here and fire from _update() once the fade has
	// settled. Loading a save slot arms none, like on_enter.
	auto_armed.clear();
	for (int i = 0; i < triggers.size(); i++) {
		if (triggers[i].get_type() == Variant::DICTIONARY && _get_string(triggers[i], "type") == "auto") {
			auto_armed.insert(area_id + ":" + _get_string(triggers[i], "id"));
		}
	}
	return true;
}

void StudioPlayPage::_request_area_change(const String &p_kind, const String &p_id, const String &p_door) {
	if (fade_state != FADE_NONE) {
		return;
	}
	if (dialogue_active && !lock_movement) {
		_close_free_walk_dialogue(TTR("the area changed"));
	}
	pending_kind = p_kind;
	pending_id = p_id;
	pending_door = p_door;
	fade_state = FADE_OUT;
}

// Moves the player to door p_door_id in whichever scene or map has it. False if no area has it.
bool StudioPlayPage::_transfer_to_door(const String &p_door_id) {
	const Array areas = StudioDoors::list_areas();
	const int index = StudioDoors::find_area_of_door(areas, p_door_id);
	if (index < 0) {
		return false;
	}
	const Dictionary target = areas[index];
	_request_area_change(target["kind"], target["id"], p_door_id);
	return true;
}

void StudioPlayPage::_play_music(const String &p_path) {
	if (p_path == current_music) {
		return; // Same track keeps playing across areas.
	}
	const Ref<AudioStream> stream = _load_audio(p_path);
	if (stream.is_null()) {
		_log(vformat(TTR("Missing music: %s"), p_path), LOG_ERROR);
		return;
	}
	current_music = p_path;
	music_fade_time = 0;
	// A Database Music entry for this file (Stage 4D Part 2) sets the volume and loop points.
	Dictionary entry;
	const Array tracks = StudioDatabasePage::list_entries(StudioDatabasePage::REG_MUSIC);
	for (int i = 0; i < tracks.size() && entry.is_empty(); i++) {
		if (_res_path(_get_string(tracks[i], "path"), MUSIC_DIR) == p_path) {
			entry = tracks[i];
		}
	}
	music_volume = entry.is_empty() ? real_t(1) : CLAMP(real_t(_get_float(entry, "volume", 1.0)), real_t(0), real_t(1));
	music_loop = !entry.is_empty() && _get_bool(entry, "loop", true);
	music_loop_start = entry.is_empty() ? real_t(0) : MAX(real_t(0), real_t(_get_float(entry, "loop_start", 0.0)));
	music_loop_end = entry.is_empty() ? real_t(0) : MAX(real_t(0), real_t(_get_float(entry, "loop_end", 0.0)));
	music_player->set_volume_db(Math::linear_to_db(MAX(real_t(0.0001), music_volume)));
	music_player->set_stream(stream);
	music_player->play();
	_log(vformat(TTR("Music: %s"), p_path.get_file()), LOG_FX);
}

void StudioPlayPage::_play_sfx(const String &p_path) {
	const Ref<AudioStream> stream = _load_audio(p_path);
	if (stream.is_null()) {
		_log(vformat(TTR("Missing sound: %s"), p_path), LOG_ERROR);
		return;
	}
	sfx_player->set_stream(stream);
	sfx_player->play();
}

// The world area one screen shows: 1920 x 1080 for scenes, 16 x 9 tiles for maps, divided by the
// effective zoom (the area's camera_zoom times the dialogue zoom factor).
Vector2 StudioPlayPage::_get_view_size() const {
	const Vector2 base = mode == MODE_MAP ? MAP_VIEW_TILES * MAX(1, _get_int(area, "tile_size", 48)) : SCENE_VIEW;
	return base / MAX(real_t(0.05), base_zoom * script_zoom);
}

// A character ID from an ID or a display name (case-insensitive), like dialogue speaker names.
String StudioPlayPage::_resolve_character(const String &p_name) const {
	const String wanted = p_name.strip_edges().to_lower();
	for (const String &id : character_ids) {
		const CharacterVisual *visual = characters.getptr(id);
		const String display = visual ? _get_string(visual->record, "display_name").to_lower() : String();
		if (!wanted.is_empty() && (id.to_lower() == wanted || display == wanted || id.to_lower().ends_with("_char_" + wanted))) {
			return id;
		}
	}
	return p_name.strip_edges(); // Unknown to characters.json; may still match a placed character_id.
}

// The point the camera centers on: the player, or a placed cast member after [CAMERA: focus who].
Vector2 StudioPlayPage::_get_focus_point() const {
	if (camera_focus != "player") {
		const Actor *actor = actors.getptr(camera_focus);
		if (actor) {
			return actor->feet;
		}
	}
	return player_position;
}

void StudioPlayPage::_update(double p_delta) {
	// Area change: fade out, swap the area at black, fade back in.
	if (fade_state == FADE_OUT) {
		fade_alpha = MIN(1.0, fade_alpha + p_delta / FADE_TIME);
		if (fade_alpha >= 1.0) {
			if (!_enter_area(pending_kind, pending_id, pending_door)) {
				_log(TTR("Area change failed; staying here."), LOG_ERROR);
			}
			fade_state = FADE_IN;
		}
	} else if (fade_state == FADE_IN) {
		fade_alpha = MAX(0.0, fade_alpha - p_delta / FADE_TIME);
		if (fade_alpha <= 0.0) {
			fade_state = FADE_NONE;
		}
	}
	story_fade = Math::move_toward(story_fade, story_fade_target, real_t(p_delta * story_fade_speed));
	shake_time = MAX(0.0, shake_time - p_delta);
	script_zoom = Math::move_toward(script_zoom, script_zoom_target, real_t(p_delta * zoom_speed));
	_update_screen_effects(p_delta);
	screen_layer->update(real_t(p_delta));
	_update_actors(p_delta);
	_update_ambience(p_delta);

	// Events: finish what the running event waits for, then run its next commands.
	if (dialogue_active && placeholder_time > 0) {
		placeholder_time -= real_t(p_delta);
		if (placeholder_time <= 0) {
			_end_placeholder();
		}
	}
	_update_event_waits(p_delta);
	if (!event_stack.is_empty() && event_wait == WAIT_NONE && fade_state == FADE_NONE) {
		_run_event();
	}

	// Movement, only while the game view has focus, no locked dialogue is open and no event runs
	// (an event's `move` of the player still moves it).
	Vector2 input;
	if (video_transition && !cutscene_player->is_playing()) {
		video_transition = false;
		cutscene_player->hide();
		cutscene_player->set_stream(Ref<VideoStream>());
		_request_area_change(video_kind, video_id, video_door);
	}
	// An unlocked dialogue (Lock Movement off on its Dialogues & Text command) lets the player walk
	// although its event is waiting on it.
	const bool free_walk = _is_free_walk_dialogue();
	const bool can_move = fade_state == FADE_NONE && !input_locked && !(dialogue_active && lock_movement) && (event_stack.is_empty() || free_walk) && !player_scripted && !cutscene_player->is_visible() && canvas->has_focus();
	if (can_move) {
		const Input *in = Input::get_singleton();
		input.x = (in->is_key_pressed(Key::D) || in->is_key_pressed(Key::RIGHT) ? 1 : 0) - (in->is_key_pressed(Key::A) || in->is_key_pressed(Key::LEFT) ? 1 : 0);
		if (mode == MODE_MAP || (mode == MODE_SCENE_3D && free_movement)) {
			input.y = (in->is_key_pressed(Key::S) || in->is_key_pressed(Key::DOWN) ? 1 : 0) - (in->is_key_pressed(Key::W) || in->is_key_pressed(Key::UP) ? 1 : 0);
		}
	}
	if (click_walk_index >= 0 && (input != Vector2() || input_locked || fade_state != FADE_NONE || dialogue_active || !event_stack.is_empty() || player_scripted || cutscene_player->is_visible() || video_transition)) {
		click_walk_index = -1; // Keys, dialogue, events and area changes end a walk to a clicked thing.
	}
	moving = input != Vector2() || player_scripted || click_walk_index >= 0;
	if (mode == MODE_SCENE) {
		_move_scene_player(input, p_delta);
	} else if (mode == MODE_MAP) {
		_move_map_player(input, p_delta);
	} else if (mode == MODE_SCENE_3D) {
		_update_moving_solids_3d(); // Dynamic and pushable props move between frames.
		if (click_walk_index >= 0) {
			_update_click_walk_3d(p_delta);
		} else {
			_move_player_3d(input, p_delta);
		}
		_update_fall_3d(p_delta);
	}
	anim_time += p_delta;
	reach_hint_time = MAX(real_t(0), reach_hint_time - real_t(p_delta));
	interact_block_time = MAX(real_t(0), interact_block_time - real_t(p_delta));
	if (fade_state == FADE_NONE && !dialogue_active && event_stack.is_empty() && !cutscene_player->is_visible() && !video_transition) {
		if (!_check_autorun()) {
			_check_zones();
		}
	} else if (free_walk && fade_state == FADE_NONE && !cutscene_player->is_visible() && !video_transition) {
		// Walking with a dialogue open: triggers wait until it closes, but a screen-edge exit still
		// leaves (closing the dialogue first).
		_check_free_walk_exits();
	}

	if (mode == MODE_SCENE_3D) {
		// 3D areas: the camera director (follow, Camera Move slides) and the sprites, then the overlays.
		_update_camera_3d(p_delta);
		_sync_sprites_3d();
		_update_lights_3d(p_delta);
		_update_prop_motions_3d(p_delta);
		weather_fx.update(real_t(p_delta), _weather_focus_3d());
		_redraw_layers();
		return;
	}

	// Camera eases toward its target and stays inside the area (centered if the area is smaller).
	// Scenes follow the focus horizontally and center vertically at 540 + camera_offset_y; maps
	// follow the focus plus (camera_offset_x, camera_offset_y).
	const Vector2 view = _get_view_size();
	Vector2 world = SCENE_VIEW;
	if (mode == MODE_SCENE) {
		world = Vector2(MAX(SCENE_VIEW.x, real_t(_get_int(area, "width", 1920))), SCENE_VIEW.y);
	} else if (mode == MODE_MAP) {
		world = Vector2(_get_int(area, "width", 50), _get_int(area, "height", 50)) * MAX(1, _get_int(area, "tile_size", 48));
	}
	const Vector2 focus = _get_focus_point();
	const Vector2 target = mode == MODE_SCENE ? Vector2(focus.x, SCENE_VIEW.y * 0.5 + camera_offset.y) : focus + camera_offset;
	Vector2 desired;
	for (int axis = 0; axis < 2; axis++) {
		desired[axis] = world[axis] <= view[axis] ? (world[axis] - view[axis]) * 0.5 : CLAMP(target[axis] - view[axis] * 0.5, real_t(0), world[axis] - view[axis]);
	}
	camera = snap_camera ? desired : camera.lerp(desired, real_t(1.0 - Math::exp(-CAMERA_EASE * p_delta)));
	snap_camera = false;
	_redraw_layers();
}

void StudioPlayPage::_move_scene_player(const Vector2 &p_input, double p_delta) {
	if (p_input.x == 0) {
		return;
	}
	facing = p_input.x < 0 ? "left" : "right";
	const real_t width = MAX(SCENE_VIEW.x, real_t(_get_int(area, "width", 1920)));
	const Vector2 next(CLAMP(player_position.x + p_input.x * SCENE_SPEED * _speed_multiplier("player") * real_t(p_delta), real_t(0), width), player_position.y);
	// Solid prop NPCs (Stage 4C.5) stop the player, unless the player already overlaps one.
	const Vector<int> already = _get_blocking_props(player_position);
	for (int index : _get_blocking_props(next)) {
		if (!already.has(index)) {
			return;
		}
	}
	player_position = next;
}

void StudioPlayPage::_move_map_player(const Vector2 &p_input, double p_delta) {
	if (p_input == Vector2()) {
		return;
	}
	facing = Math::abs(p_input.x) > Math::abs(p_input.y) ? (p_input.x < 0 ? "left" : "right") : (p_input.y < 0 ? "up" : "down");
	const real_t tile = MAX(1, _get_int(area, "tile_size", 48));
	const Vector2 step = p_input.normalized() * MAP_SPEED_TILES * tile * _speed_multiplier("player") * real_t(p_delta);
	// Move one axis at a time, so the player slides along walls instead of sticking.
	const Vector2 along_x = player_position + Vector2(step.x, 0);
	if (!_is_map_blocked(along_x)) {
		player_position = along_x;
	}
	const Vector2 along_y = player_position + Vector2(0, step.y);
	if (!_is_map_blocked(along_y)) {
		player_position = along_y;
	}
}

// ---------------------------------------------------------------------------
// Prop NPCs and Quick Talk (Stage 4C.5 Part 3).

Dictionary StudioPlayPage::_get_prop_state(const Dictionary &p_prop) const {
	return StudioPropPages::resolve(p_prop, run_flags);
}

bool StudioPlayPage::_get_prop_npc_frame(const Dictionary &p_state, Ref<Texture2D> &r_sheet, Rect2 &r_source) const {
	const String preset_id = p_state.get("npc_preset", String());
	if (preset_id.is_empty()) {
		return false;
	}
	const Dictionary preset = StudioNpc::find_preset(prop_npc_presets, preset_id);
	const bool is_map = mode == MODE_MAP;
	const String path = _get_string(preset, is_map ? "rpg_sheet" : "story_sheet");
	if (path.is_empty()) {
		return false;
	}
	if (!npc_sheet_cache.has(path)) {
		npc_sheet_cache[path] = StudioNpc::load_sheet(path);
	}
	r_sheet = npc_sheet_cache[path];
	if (r_sheet.is_null()) {
		return false;
	}
	const String facing = p_state.get("facing", String());
	r_source = StudioNpc::get_idle_rect(preset, is_map, facing.is_empty() ? String(is_map ? "down" : "right") : facing, r_sheet->get_size());
	return true;
}

// Maps: the same box as a solid cast member. Scenes: a span around the prop's x, so walking into it
// stops the player. A Set Collision "player passable" walks through these too.
Vector<int> StudioPlayPage::_get_blocking_props(const Vector2 &p_feet) const {
	Vector<int> result;
	if ((mode != MODE_MAP && mode != MODE_SCENE) || player_passable) {
		return result;
	}
	const real_t tile = MAX(1, _get_int(area, "tile_size", 48));
	const Rect2 player_box(p_feet + Vector2(-tile * 0.3, -tile * 0.35), Vector2(tile * 0.6, tile * 0.35 - 1));
	const Array props = _get_array(area, "props");
	for (int i = 0; i < props.size(); i++) {
		if (props[i].get_type() != Variant::DICTIONARY || _get_bool(props[i], "passable", false)) {
			continue;
		}
		const Dictionary state = _get_prop_state(props[i]);
		Ref<Texture2D> sheet;
		Rect2 source;
		if (!bool(state["visible"]) || !_get_prop_npc_frame(state, sheet, source)) {
			continue; // Only shown prop NPCs are solid; static props never were.
		}
		const Vector2 feet(_get_int(props[i], "x", 0), _get_int(props[i], "y", 0));
		if (mode == MODE_MAP) {
			const Rect2 prop_box(feet + Vector2(-tile * 0.45, -tile * 0.7), Vector2(tile * 0.9, tile * 0.65));
			if (player_box.intersects(prop_box)) {
				result.push_back(i);
			}
		} else {
			const real_t half = source.size.x * _get_float(props[i], "scale", 1.0) * 0.3 + 30;
			if (Math::abs(p_feet.x - feet.x) < half) {
				result.push_back(i);
			}
		}
	}
	return result;
}

// Maps: within 1.5 tiles of the prop's feet. Scenes: within half its drawn width plus 90 px across and
// 240 px up or down.
bool StudioPlayPage::_is_prop_in_reach(int p_index, const Dictionary &p_state) const {
	const Array props = _get_array(area, "props");
	if (p_index < 0 || p_index >= props.size() || props[p_index].get_type() != Variant::DICTIONARY) {
		return false;
	}
	const Dictionary prop = props[p_index];
	const Vector2 offset = Vector2(_get_int(prop, "x", 0), _get_int(prop, "y", 0)) - player_position;
	if (mode == MODE_MAP) {
		return offset.length() <= MAX(1, _get_int(area, "tile_size", 48)) * 1.5;
	}
	Ref<Texture2D> sheet;
	Rect2 source;
	real_t width = 64;
	if (_get_prop_npc_frame(p_state, sheet, source)) {
		width = source.size.x;
	} else if (p_index < prop_textures.size() && prop_textures[p_index].is_valid()) {
		width = prop_textures[p_index]->get_width();
	}
	return Math::abs(offset.x) <= width * _get_float(prop, "scale", 1.0) * 0.5 + 90 && Math::abs(offset.y) <= 240;
}

int StudioPlayPage::_find_talking_prop() const {
	const Array props = _get_array(area, "props");
	const real_t tile = MAX(1, _get_int(area, "tile_size", 48));
	int best = -1;
	real_t best_distance = 0;
	for (int i = 0; i < props.size(); i++) {
		if (props[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary state = _get_prop_state(props[i]);
		if (!bool(state["visible"]) || PackedStringArray(state["lines"]).is_empty()) {
			continue;
		}
		const Vector2 offset = Vector2(_get_int(props[i], "x", 0), _get_int(props[i], "y", 0)) - player_position;
		if (_is_prop_in_reach(i, state) && (best < 0 || offset.length() < best_distance)) {
			best = i;
			best_distance = offset.length();
		}
	}
	return best;
}

// Turns the player toward the prop and runs its Quick Talk as a built-in event, so movement locks as
// for any event and the optional Set Switch happens after the last line.
// Empties the "focus" style of p_control (and, with p_is_root false, takes it out of the focus chain) and
// does the same for everything under it. The game canvas itself keeps FOCUS_ALL so keys reach the game.
void StudioPlayPage::_strip_focus_rings(Control *p_control, bool p_is_root) {
	Ref<StyleBoxEmpty> none;
	none.instantiate();
	p_control->add_theme_style_override(SNAME("focus"), none);
	if (!p_is_root) {
		p_control->set_focus_mode(FOCUS_NONE);
	}
	for (int i = 0; i < p_control->get_child_count(); i++) {
		if (Control *child = Object::cast_to<Control>(p_control->get_child(i))) {
			_strip_focus_rings(child, false);
		}
	}
}

void StudioPlayPage::_start_prop_talk(int p_index) {
	const Array props = _get_array(area, "props");
	if (p_index < 0 || p_index >= props.size() || props[p_index].get_type() != Variant::DICTIONARY) {
		return;
	}
	const Dictionary prop = props[p_index];
	const Dictionary state = _get_prop_state(prop);
	const Vector2 offset = Vector2(_get_int(prop, "x", 0), _get_int(prop, "y", 0)) - player_position;
	player_rest.clear(); // Turning to it is deliberate.
	if (mode == MODE_MAP) {
		facing = Math::abs(offset.x) > Math::abs(offset.y) ? (offset.x < 0 ? "left" : "right") : (offset.y < 0 ? "up" : "down");
	} else if (offset.x != 0) {
		facing = offset.x < 0 ? "left" : "right";
	}
	const String prop_id = _get_string(prop, "id");
	Array commands;
	Dictionary talk;
	talk["cmd"] = "quick_talk";
	talk["speaker"] = state["speaker"];
	Array lines;
	const PackedStringArray state_lines = state["lines"];
	for (const String &line : state_lines) {
		lines.push_back(line);
	}
	talk["lines"] = lines;
	talk["prop"] = prop_id;
	commands.push_back(talk);
	const String set_switch = state["set_switch"];
	if (!set_switch.is_empty()) {
		Dictionary set;
		set["cmd"] = "set_flag";
		set["flag"] = set_switch;
		set["value"] = state["set_switch_value"];
		commands.push_back(set);
	}
	EventFrame frame;
	frame.event_id = "prop:" + prop_id;
	frame.commands = commands;
	event_stack.push_back(frame);
	_log(vformat(TTR("Talk to %s (page %d)"), prop_id, int(state["page"]) + 1), LOG_WORLD);
}

// A cast member's solid box is most of its tile, up from its feet. A cast member the player already
// overlaps (one placed on the spawn, turned solid, or moved onto the player) doesn't block, so the player
// can always step away.
Vector<String> StudioPlayPage::_get_blocking_cast(const Vector2 &p_feet) const {
	Vector<String> result;
	if (mode != MODE_MAP || player_passable) {
		return result;
	}
	const real_t tile = MAX(1, _get_int(area, "tile_size", 48));
	const Rect2 player_box(p_feet + Vector2(-tile * 0.3, -tile * 0.35), Vector2(tile * 0.6, tile * 0.35 - 1));
	for (const KeyValue<String, Actor> &E : actors) {
		const Actor &actor = E.value;
		if (actor.passable || !actor.visible || !_switch_matches(actor.condition_switch, actor.condition_on)) {
			continue;
		}
		const Rect2 actor_box(actor.feet + Vector2(-tile * 0.45, -tile * 0.7), Vector2(tile * 0.9, tile * 0.65));
		if (player_box.intersects(actor_box)) {
			result.push_back(E.key);
		}
	}
	return result;
}

// The player's feet box (60% of a tile wide, 35% tall) against blocked cells and the map edge.
bool StudioPlayPage::_is_map_blocked(const Vector2 &p_feet) const {
	const real_t tile = MAX(1, _get_int(area, "tile_size", 48));
	const Array collision = _get_array(area, "collision");
	const int width = _get_int(area, "width", 50);
	const int height = _get_int(area, "height", 50);
	const Vector2 corners[] = {
		p_feet + Vector2(-tile * 0.3, -1),
		p_feet + Vector2(tile * 0.3, -1),
		p_feet + Vector2(-tile * 0.3, -tile * 0.35),
		p_feet + Vector2(tile * 0.3, -tile * 0.35),
	};
	for (const Vector2 &corner : corners) {
		const int x = Math::floor(corner.x / tile);
		const int y = Math::floor(corner.y / tile);
		if (x < 0 || y < 0 || x >= width || y >= height || _grid_value(collision, x, y, 0) != 0) {
			return true;
		}
	}
	const Vector<String> already = _get_blocking_cast(player_position);
	for (const String &who : _get_blocking_cast(p_feet)) {
		if (!already.has(who)) {
			return true;
		}
	}
	const Vector<int> props_already = _get_blocking_props(player_position);
	for (int index : _get_blocking_props(p_feet)) {
		if (!props_already.has(index)) {
			return true;
		}
	}
	return false;
}

// Scenes: x, y is the bottom-center in pixels. Maps: x, y is the top-left tile, width / height in tiles.
Rect2 StudioPlayPage::_get_zone_rect(const Dictionary &p_zone) const {
	if (mode == MODE_MAP) {
		const real_t tile = MAX(1, _get_int(area, "tile_size", 48));
		return Rect2(Vector2(_get_int(p_zone, "x", 0), _get_int(p_zone, "y", 0)) * tile, Vector2(_get_int(p_zone, "width", 1), _get_int(p_zone, "height", 1)) * tile);
	}
	const Vector2 size(_get_int(p_zone, "width", 120), _get_int(p_zone, "height", 240));
	return Rect2(Vector2(_get_int(p_zone, "x", 0) - size.x * 0.5, _get_int(p_zone, "y", 0) - size.y), size);
}

// Sidescrollers: the player only walks left and right along the floor, so its feet stay at the y it
// started at (the Player start, or the door it arrived through). A zone therefore counts by x only: the
// player is in it while its x is inside the zone's width. The zone's y and height only place the box.
// Maps: the feet point must be inside the tile box.
bool StudioPlayPage::_player_in_zone(const Dictionary &p_zone) const {
	const Rect2 rect = _get_zone_rect(p_zone);
	if (mode == MODE_SCENE) {
		return player_position.x >= rect.position.x && player_position.x < rect.get_end().x;
	}
	return rect.has_point(player_position - Vector2(0, 1));
}

// Tripwires fire when the player walks in; screen-edge exits are taken by walking into them. The
// door the player arrived at stays inactive until the player has stepped out of it.
void StudioPlayPage::_check_zones() {
	if (mode == MODE_SCENE_3D) {
		_check_zones_3d();
		return;
	}
	const Array exits = _get_array(area, "exits");
	if (!arrived_door.is_empty()) {
		bool inside = false;
		for (int i = 0; i < exits.size(); i++) {
			inside = inside || (exits[i].get_type() == Variant::DICTIONARY && _get_string(exits[i], "id") == arrived_door && _player_in_zone(exits[i]));
		}
		if (!inside) {
			arrived_door = String();
		}
	}
	const Array triggers = _get_array(area, "triggers");
	for (int i = 0; i < triggers.size(); i++) {
		if (triggers[i].get_type() != Variant::DICTIONARY || _get_string(triggers[i], "type") != "tripwire") {
			continue;
		}
		const String key = area_id + ":" + _get_string(triggers[i], "id");
		if (!_condition_met(triggers[i])) {
			zones_inside.erase(key); // Off by its Switch condition; it can fire once the Switch matches.
			continue;
		}
		if (_player_in_zone(triggers[i])) {
			if (!zones_inside.has(key)) {
				zones_inside.insert(key);
				_fire_trigger(triggers[i], false);
				if (dialogue_active || !event_stack.is_empty()) {
					return;
				}
			}
		} else {
			zones_inside.erase(key);
		}
	}
	for (int i = 0; i < exits.size(); i++) {
		if (exits[i].get_type() == Variant::DICTIONARY && _get_string(exits[i], "type") == "screen_edge" && _get_string(exits[i], "id") != arrived_door && _player_in_zone(exits[i])) {
			_take_exit(exits[i]);
			return;
		}
	}
}

// Autorun (Stage 4D Part 2, see STUDIO_SPEC.md, "Autorun triggers"): once the area has faded in and no
// dialogue, cutscene or event runs, the first armed `auto` trigger whose Switch condition passes starts
// its event. Each is armed once per area entry, and `once` (the default) keeps it to one run per
// playtest. A trigger with once off re-arms whenever its Switch condition stops passing, so a Switch
// flip can start it again without it looping on its own.
bool StudioPlayPage::_check_autorun() {
	if (auto_armed.is_empty()) {
		return false;
	}
	const Array triggers = _get_array(area, "triggers");
	for (int i = 0; i < triggers.size(); i++) {
		if (triggers[i].get_type() != Variant::DICTIONARY || _get_string(triggers[i], "type") != "auto") {
			continue;
		}
		const Dictionary trigger = triggers[i];
		const String key = area_id + ":" + _get_string(trigger, "id");
		const bool once = _get_bool(trigger, "once", true);
		if (!_condition_met(trigger)) {
			if (!once) {
				auto_armed.insert(key);
			}
			continue;
		}
		if (!auto_armed.has(key)) {
			continue;
		}
		auto_armed.erase(key);
		if (once && fired_triggers.has(key)) {
			continue;
		}
		_log(vformat(TTR("Autorun %s"), _get_string(trigger, "id")), LOG_WORLD);
		_fire_trigger(trigger, false);
		if (dialogue_active || !event_stack.is_empty()) {
			return true;
		}
	}
	return false;
}

// E / Enter / Space: doors and locked exits first, then interact triggers.
void StudioPlayPage::_interact() {
	if (fade_state != FADE_NONE || !event_stack.is_empty() || dialogue_active || interact_block_time > 0) {
		return;
	}
	if (mode == MODE_SCENE_3D) {
		_interact_3d(); // Action-key exits and event triggers the player stands in.
		return;
	}
	const Array exits = _get_array(area, "exits");
	for (int i = 0; i < exits.size(); i++) {
		if (exits[i].get_type() == Variant::DICTIONARY && _get_string(exits[i], "type") != "screen_edge" && _get_string(exits[i], "id") != arrived_door && _player_in_zone(exits[i])) {
			_take_exit(exits[i]);
			return;
		}
	}
	const Array triggers = _get_array(area, "triggers");
	for (int i = 0; i < triggers.size(); i++) {
		if (triggers[i].get_type() == Variant::DICTIONARY && _get_string(triggers[i], "type") == "interact" && _player_in_zone(triggers[i]) && _condition_met(triggers[i])) {
			_fire_trigger(triggers[i], false);
			return;
		}
	}
	// Then props whose active State Page has Quick Talk lines (Stage 4C.5).
	const int talker = _find_talking_prop();
	if (talker >= 0) {
		_start_prop_talk(talker);
	}
}

// Runs the trigger's event; an older trigger with only dialogue_id plays that dialogue instead.
void StudioPlayPage::_fire_trigger(const Dictionary &p_trigger, bool p_force) {
	const String key = area_id + ":" + _get_string(p_trigger, "id");
	const bool once = _get_bool(p_trigger, "once", true);
	if (!p_force && once && fired_triggers.has(key)) {
		return;
	}
	if (!event_stack.is_empty()) {
		return; // One event at a time.
	}
	const String event_id = _get_string(p_trigger, "event_id");
	const String dialogue_id = _get_string(p_trigger, "dialogue_id");
	const Dictionary rm_cmd = StudioRmGizmos::inline_command(p_trigger); // rm-studio only.
	if (event_id.is_empty() && dialogue_id.is_empty() && rm_cmd.is_empty()) {
		_log(vformat(TTR("Trigger %s has no event."), _get_string(p_trigger, "id")), LOG_ERROR);
		return;
	}
	if (once) {
		fired_triggers.insert(key);
	}
	if (!rm_cmd.is_empty()) {
		// rm-studio only: the game runs the inline command (before the event); Play has no /root/RMSurvival.
		const String cmd = rm_cmd.get("cmd", "");
		_log(vformat(TTR("Trigger %s: Reality's Mirage %s%s: runs in the game only; skipped."), _get_string(p_trigger, "id"), cmd, StudioRmEvents::describe(rm_cmd)), LOG_INFO);
		if (event_id.is_empty() && dialogue_id.is_empty()) {
			return;
		}
	}
	if (!event_id.is_empty()) {
		_log(vformat(TTR("Trigger %s: %s"), _get_string(p_trigger, "id"), event_id), LOG_WORLD);
		if (_start_event(event_id, false)) {
			_run_event();
		}
		return;
	}
	_log(vformat(TTR("Trigger %s: dialogue %s (older trigger)"), _get_string(p_trigger, "id"), dialogue_id), LOG_WORLD);
	_start_dialogue(dialogue_id);
}

void StudioPlayPage::_take_exit(const Dictionary &p_exit) {
	if (_get_string(p_exit, "type") == "locked") {
		const String message = _get_string(p_exit, "locked_message");
		_show_message(message.is_empty() ? TTR("It's locked.") : message);
		return;
	}
	// A linked door: arrive at that door in whichever scene or map has it.
	String kind;
	String id;
	String door;
	const String target_door = _get_string(p_exit, "target_door");
	if (!target_door.is_empty()) {
		const Array areas = StudioDoors::list_areas();
		const int index = StudioDoors::find_area_of_door(areas, target_door);
		if (index >= 0) {
			kind = Dictionary(areas[index])["kind"];
			id = Dictionary(areas[index])["id"];
			door = target_door;
		} else {
			_log(vformat(TTR("Door %s: no area has %s."), _get_string(p_exit, "id"), target_door), LOG_ERROR);
		}
	}
	// Unlinked: an older exit's target area, at its Player start.
	if (id.is_empty()) {
		kind = "scene";
		id = _get_string(p_exit, "target_scene");
		if (mode == MODE_MAP) {
			kind = _get_string(p_exit, "target_type") == "scene" ? "scene" : "map";
			id = _get_string(p_exit, "target_id");
		}
	}
	if (id.is_empty()) {
		_show_message(TTR("This door isn't linked yet."));
		return;
	}
	// A video transition plays the door's video first, then changes area.
	if (_get_string(p_exit, "transition") == "video") {
		const String video = _get_string(p_exit, "transition_video");
		if (_play_transition_video(video, kind, id, door)) {
			return;
		}
		_log(vformat(TTR("Door %s: can't play %s; fading instead."), _get_string(p_exit, "id"), video), LOG_ERROR);
	}
	_request_area_change(kind, id, door);
}

// Plays a .ogv over the game view with its Cutscenes tab settings (volume, skippable). The video can be
// skipped only when both p_command_skippable and the video's own setting allow it.
bool StudioPlayPage::_play_video(const String &p_path, bool p_command_skippable) {
	Ref<VideoStream> video;
	if (!p_path.is_empty() && ResourceLoader::exists(p_path, "VideoStream")) {
		video = ResourceLoader::load(p_path, "VideoStream");
	}
	if (video.is_null()) {
		return false;
	}
	const Dictionary settings = StudioCutscenesPage::find_cutscene(p_path);
	cutscene_skippable = p_command_skippable && _get_bool(settings, "skippable", true);
	cutscene_player->set_volume(CLAMP(real_t(_get_float(settings, "volume", 1.0)), real_t(0), real_t(1)));
	cutscene_player->set_stream(video);
	cutscene_player->show();
	cutscene_player->play();
	_log(vformat(TTR("Cutscene: %s%s"), _get_string(settings, "title"), cutscene_skippable ? TTR(" (skippable)") : String()), LOG_FX);
	return true;
}

bool StudioPlayPage::_play_transition_video(const String &p_path, const String &p_kind, const String &p_id, const String &p_door) {
	if (!_play_video(p_path, true)) {
		return false;
	}
	video_transition = true;
	video_kind = p_kind;
	video_id = p_id;
	video_door = p_door;
	return true;
}

// ---------------------------------------------------------------------------
// Drawing.

void StudioPlayPage::_canvas_draw() {
	const Size2 size = canvas->get_size();
	if (mode != MODE_SCENE_3D) {
		canvas->draw_rect(Rect2(Point2(), size), Color(0, 0, 0)); // 3D areas show world_3d behind the canvas.
	}
	const bool live = playing && mode != MODE_NONE;
	StudioFx::set_atmosphere(atmosphere_overlay, live ? atmo_values[0] : 0, live ? atmo_values[1] : 0, live ? atmo_values[2] : 0);
	if (!live) {
		return;
	}
	const real_t scale = size.x / _get_view_size().x;
	if (shake_time > 0) {
		const real_t strength = shake_power * 2 * (shake_time / MAX(real_t(0.01), shake_duration));
		canvas->draw_set_transform(Vector2(Math::sin(anim_time * 90.0), Math::cos(anim_time * 75.0)) * strength * EDSCALE);
	}
	if (mode == MODE_SCENE_3D) {
		canvas->draw_set_transform(Vector2()); // The 3D camera shakes instead.
		_draw_overheads_3d();
		_draw_mood(scale);
	} else if (mode == MODE_SCENE) {
		_draw_scene(scale);
	} else {
		_draw_map(scale);
	}
	canvas->draw_set_transform(Vector2());

	_draw_screen_effects();
	// Fades, nameplates and the focus hint are drawn by the HUD layer, over the lights and atmosphere.
}

// ---------------------------------------------------------------------------
// Stage 4D Part 1: lights, god rays, the HUD and hover nameplates.

void StudioPlayPage::_redraw_layers() {
	canvas->queue_redraw();
	if (ray_layer) {
		ray_layer->queue_redraw();
	}
	if (light_layer) {
		light_layer->queue_redraw();
	}
	if (hud_layer) {
		hud_layer->queue_redraw();
	}
}

bool StudioPlayPage::_is_light_on(const Dictionary &p_light) const {
	return _get_bool(p_light, "enabled", true) && _condition_met(p_light);
}

// The lights that are on now (Set Light / Ray and Only When Switch, Stage 4D Part 2).
Array StudioPlayPage::_get_active_lights() const {
	Array result;
	const Array lights = _get_array(area, "lights");
	for (int i = 0; i < lights.size(); i++) {
		if (lights[i].get_type() == Variant::DICTIONARY && _is_light_on(lights[i])) {
			result.push_back(lights[i]);
		}
	}
	return result;
}

Color StudioPlayPage::_light_tint(const Vector2 &p_world) const {
	return StudioFx::light_tint_at(_get_active_lights(), p_world, anim_time);
}

void StudioPlayPage::_set_shake_transform(CanvasItem *p_layer) const {
	if (shake_time > 0) {
		const real_t strength = shake_power * 2 * (shake_time / MAX(real_t(0.01), shake_duration));
		p_layer->draw_set_transform(Vector2(Math::sin(anim_time * 90.0), Math::cos(anim_time * 75.0)) * strength * EDSCALE);
	}
}

// God rays: per-pixel shader beams (feathered sides, exponential fade, dust and shimmer animated by the
// shader), add-blended over the world and shaking with it.
void StudioPlayPage::_draw_ray_layer() {
	if (!playing || mode == MODE_NONE || mode == MODE_SCENE_3D) { // 2D lights and god rays only.
		return;
	}
	const real_t scale = canvas->get_size().x / _get_view_size().x;
	_set_shake_transform(ray_layer);
	const Array rays = _get_array(area, "god_rays");
	for (int i = 0; i < rays.size(); i++) {
		if (rays[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary ray = rays[i];
		if (!_is_light_on(ray)) {
			continue;
		}
		const Vector2 origin = (Vector2(_get_int(ray, "x", 0), _get_int(ray, "y", 0)) - camera) * scale;
		StudioFx::draw_god_ray(ray_layer, origin, _get_float(ray, "angle", 15), _get_float(ray, "width", 220) * scale, _get_float(ray, "length", 700) * scale, StudioFx::get_color(ray, "color", Color(1.0, 0.95, 0.75)), _get_float(ray, "intensity", 0.7), _get_float(ray, "softness", 1.0), _get_float(ray, "dust", 0.4), _get_float(ray, "shimmer", 0.3));
	}
	ray_layer->draw_set_transform(Vector2());
}

// Point lights: per-pixel shader glows in their style and softness, flickering, add-blended.
void StudioPlayPage::_draw_light_layer() {
	if (!playing || mode == MODE_NONE || mode == MODE_SCENE_3D) { // 2D lights and god rays only.
		return;
	}
	const real_t scale = canvas->get_size().x / _get_view_size().x;
	_set_shake_transform(light_layer);
	const Array lights = _get_array(area, "lights");
	for (int i = 0; i < lights.size(); i++) {
		if (lights[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary light = lights[i];
		if (!_is_light_on(light)) {
			continue;
		}
		const Vector2 center = (Vector2(_get_int(light, "x", 0), _get_int(light, "y", 0)) - camera) * scale;
		StudioFx::draw_light(light_layer, center, _get_float(light, "radius", 280) * scale, StudioFx::get_color(light, "color", Color(1.0, 0.85, 0.6)), _get_float(light, "intensity", 1.0) * StudioFx::light_flicker(light, anim_time, i), _get_float(light, "softness", 1.0), StudioFx::get_light_style(light));
	}
	light_layer->draw_set_transform(Vector2());
}

void StudioPlayPage::_draw_hud() {
	if (!playing || mode == MODE_NONE) {
		return;
	}
	const Size2 size = hud_layer->get_size();
	_draw_play_nameplates(size.x / _get_view_size().x);
	if (reach_hint_time > 0 && !reach_hint_text.is_empty()) {
		StudioFx::draw_nameplate(hud_layer, reach_hint_point + Vector2(0, 22) * EDSCALE, reach_hint_text, MIN(real_t(1), reach_hint_time) * 0.85, Rect2(Point2(), size));
	}
	if (story_fade > 0) {
		hud_layer->draw_rect(Rect2(Point2(), size), Color(story_fade_color, story_fade * story_fade_color.a));
	}
	if (fade_alpha > 0) {
		hud_layer->draw_rect(Rect2(Point2(), size), Color(0, 0, 0, fade_alpha));
	}
	if (!canvas->has_focus()) {
		const Ref<Font> font = hud_layer->get_theme_font(SceneStringName(font), SNAME("Label"));
		if (font.is_valid()) {
			hud_layer->draw_string(font, Vector2(12, 24) * EDSCALE, TTR("Click here to control the player."), HORIZONTAL_ALIGNMENT_LEFT, -1, hud_layer->get_theme_font_size(SceneStringName(font_size), SNAME("Label")), Color(1, 1, 0.6));
		}
	}
}

bool StudioPlayPage::_can_point_and_click() const {
	return playing && mode != MODE_NONE && !dialogue_active && !cutscene_player->is_visible() && fade_state == FADE_NONE && event_stack.is_empty();
}

// The interactable thing at p_world: a shown cast member, a prop with Quick Talk, a door, or an
// interact trigger whose Switch condition matches. The smallest box wins, so a cast member beats the
// zone it stands in.
StudioPlayPage::HoverTarget StudioPlayPage::_pick_interactable(const Vector2 &p_world) const {
	HoverTarget best;
	const bool is_map = mode == MODE_MAP;
	const real_t tile = MAX(1, _get_int(area, "tile_size", 48));
	const auto consider = [&](int p_kind, int p_index, const String &p_actor, const Rect2 &p_rect, const String &p_name, bool p_reach) {
		if (p_name.is_empty() || !p_rect.has_point(p_world) || (best.kind >= 0 && p_rect.get_area() >= best.rect.get_area())) {
			return;
		}
		best.kind = p_kind;
		best.index = p_index;
		best.actor = p_actor;
		best.name = p_name;
		best.rect = p_rect;
		best.reach = p_reach;
	};

	for (const KeyValue<String, Actor> &E : actors) {
		const Actor &actor = E.value;
		if (!actor.visible || !_switch_matches(actor.condition_switch, actor.condition_on)) {
			continue;
		}
		const CharacterVisual *visual = characters.getptr(_visual_id(E.key));
		Size2 box_size = is_map ? Size2(tile, tile * 1.3) : Size2(96, 192) * actor.scale;
		if (!is_map && visual && visual->sprite.is_valid()) {
			box_size = Size2(visual->sprite->get_width() / MAX(1, _get_int(visual->record, "columns", 13)), visual->sprite->get_height() / MAX(1, _get_int(visual->record, "rows", 4))) * actor.scale;
		}
		String name = visual ? _get_string(visual->record, "display_name") : String();
		if (name.is_empty() && visual) {
			name = _get_string(visual->record, "name");
		}
		if (name.is_empty()) {
			name = E.key;
		}
		const Vector2 offset = actor.feet - player_position;
		const bool reach = is_map ? offset.length() <= tile * 1.5 : (Math::abs(offset.x) <= 150 && Math::abs(offset.y) <= 240);
		consider(HOVER_CAST, -1, E.key, Rect2(actor.feet - Vector2(box_size.x * 0.5, box_size.y), box_size), name, reach);
	}

	const Array props = _get_array(area, "props");
	for (int i = 0; i < props.size(); i++) {
		if (props[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary prop = props[i];
		const Dictionary state = _get_prop_state(prop);
		if (!bool(state["visible"]) || PackedStringArray(state["lines"]).is_empty()) {
			continue; // Only props that can be talked to are interactable.
		}
		Ref<Texture2D> sheet;
		Rect2 source;
		Size2 size(64, 64);
		if (_get_prop_npc_frame(state, sheet, source)) {
			size = source.size;
		} else if (i < prop_textures.size() && prop_textures[i].is_valid()) {
			size = prop_textures[i]->get_size();
		}
		size *= _get_float(prop, "scale", 1.0);
		const Vector2 feet(_get_int(prop, "x", 0), _get_int(prop, "y", 0));
		String name = _get_string(prop, "display_name");
		if (name.is_empty()) {
			name = state["speaker"];
		}
		if (name.is_empty()) {
			name = state["npc_preset"];
		}
		if (name.is_empty()) {
			name = _get_string(prop, "id");
		}
		consider(HOVER_PROP, i, String(), Rect2(feet - Vector2(size.x * 0.5, size.y), size), name, _is_prop_in_reach(i, state));
	}

	const Array exits = _get_array(area, "exits");
	for (int i = 0; i < exits.size(); i++) {
		if (exits[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary exit = exits[i];
		String name = _get_string(exit, "display_name");
		if (name.is_empty()) {
			const String title = door_titles.get(_get_string(exit, "target_door"), String());
			name = !title.is_empty() ? vformat(TTR("To %s"), title) : _get_string(exit, "id");
		}
		if (_get_string(exit, "type") == "locked") {
			name += TTR(" (locked)");
		}
		consider(HOVER_EXIT, i, String(), _get_zone_rect(exit), name, _player_in_zone(exit));
	}

	const Array triggers = _get_array(area, "triggers");
	for (int i = 0; i < triggers.size(); i++) {
		if (triggers[i].get_type() != Variant::DICTIONARY || _get_string(triggers[i], "type") != "interact" || !_condition_met(triggers[i])) {
			continue;
		}
		const String custom = _get_string(triggers[i], "display_name");
		consider(HOVER_TRIGGER, i, String(), _get_zone_rect(triggers[i]), custom.is_empty() ? _get_string(triggers[i], "id") : custom, _player_in_zone(triggers[i]));
	}
	return best;
}

// The name of the thing under the mouse, next to the cursor: full when the player can reach it, faint
// (40%) when not.
void StudioPlayPage::_draw_play_nameplates(real_t p_scale) {
	if (p_scale <= 0 || !_can_point_and_click()) {
		return;
	}
	const Vector2 mouse = hud_layer->get_local_mouse_position();
	if (!Rect2(Point2(), hud_layer->get_size()).has_point(mouse)) {
		return;
	}
	const HoverTarget target = mode == MODE_SCENE_3D ? _pick_3d(mouse) : _pick_interactable(mouse / p_scale + camera);
	if (target.kind >= 0) {
		StudioFx::draw_nameplate(hud_layer, mouse, target.name, target.reach ? 1.0 : 0.4, Rect2(Point2(), hud_layer->get_size()));
	}
}

// Left-click on something in reach does what E / Enter / Space would do next to it: a cast member runs
// the interact trigger it stands in, a prop runs its Quick Talk, a door transfers, a trigger fires. Out
// of reach, a short note says so. The player turns to face it either way.
void StudioPlayPage::_click_interact(const Vector2 &p_canvas_point) {
	if (!_can_point_and_click() || interact_block_time > 0) {
		return;
	}
	const real_t scale = canvas->get_size().x / _get_view_size().x;
	if (scale <= 0) {
		return;
	}
	const HoverTarget target = _pick_interactable(p_canvas_point / scale + camera);
	if (target.kind < 0) {
		return;
	}
	const Vector2 offset = Vector2(target.rect.get_center().x, target.rect.get_end().y) - player_position;
	player_rest.clear();
	if (mode == MODE_MAP) {
		facing = Math::abs(offset.x) > Math::abs(offset.y) ? (offset.x < 0 ? "left" : "right") : (offset.y < 0 ? "up" : "down");
	} else if (offset.x != 0) {
		facing = offset.x < 0 ? "left" : "right";
	}
	if (!target.reach) {
		reach_hint_text = vformat(TTR("%s is out of reach. Walk closer."), target.name);
		reach_hint_point = p_canvas_point;
		reach_hint_time = 1.6;
		return;
	}
	switch (target.kind) {
		case HOVER_CAST: {
			const Actor *actor = actors.getptr(target.actor);
			const Array triggers = _get_array(area, "triggers");
			for (int i = 0; i < triggers.size() && actor; i++) {
				if (triggers[i].get_type() == Variant::DICTIONARY && _get_string(triggers[i], "type") == "interact" && _condition_met(triggers[i]) && _get_zone_rect(triggers[i]).has_point(actor->feet - Vector2(0, 1))) {
					_fire_trigger(triggers[i], false);
					return;
				}
			}
			reach_hint_text = vformat(TTR("%s has nothing to say right now."), target.name);
			reach_hint_point = p_canvas_point;
			reach_hint_time = 1.6;
		} break;
		case HOVER_PROP:
			_start_prop_talk(target.index);
			break;
		case HOVER_EXIT: {
			const Array exits = _get_array(area, "exits");
			if (target.index >= 0 && target.index < exits.size()) {
				_take_exit(exits[target.index]);
			}
		} break;
		case HOVER_TRIGGER: {
			const Array triggers = _get_array(area, "triggers");
			if (target.index >= 0 && target.index < triggers.size()) {
				_fire_trigger(triggers[target.index], false);
			}
		} break;
	}
}

void StudioPlayPage::_draw_scene(real_t p_scale) {
	const Array layers = _get_array(area, "layers");
	const auto draw_layers = [&](bool p_in_front) {
		for (int i = 0; i < layers.size() && i < layer_textures.size(); i++) {
			if (layer_textures[i].is_null() || layers[i].get_type() != Variant::DICTIONARY) {
				continue;
			}
			const Dictionary layer = layers[i];
			if (_get_bool(layer, "in_front", false) != p_in_front) {
				continue;
			}
			// Same placement as the Scene Builder: (offset_x - camera_x * parallax_x, offset_y), size * scale.
			const Vector2 position(_get_float(layer, "offset_x", 0) - camera.x * _get_float(layer, "parallax_x", 1.0), _get_float(layer, "offset_y", 0));
			const Size2 layer_size = layer_textures[i]->get_size() * _get_float(layer, "scale", 1.0);
			canvas->draw_texture_rect(layer_textures[i], Rect2(position * p_scale, layer_size * p_scale), false, Color(1, 1, 1, _get_float(layer, "opacity", 1.0)));
		}
	};

	// Props stand on (x, y), bottom-center, at their scale, like the Story preview. in_front props draw
	// over the player and cast, after the in-front layers.
	const Array props = _get_array(area, "props");
	const auto draw_props = [&](bool p_in_front) {
		for (int i = 0; i < props.size(); i++) {
			if (props[i].get_type() != Variant::DICTIONARY || _get_bool(props[i], "in_front", false) != p_in_front) {
				continue;
			}
			// The active State Page decides visibility, facing and NPC preset (Stage 4C.5).
			const Dictionary state = _get_prop_state(props[i]);
			if (!bool(state["visible"])) {
				continue;
			}
			const real_t prop_scale = _get_float(props[i], "scale", 1.0);
			const Vector2 bottom_center(_get_int(props[i], "x", 0), _get_int(props[i], "y", 0));
			Ref<Texture2D> sheet;
			Rect2 source;
			if (_get_prop_npc_frame(state, sheet, source)) {
				const Size2 prop_size = source.size * prop_scale;
				Rect2 dest((bottom_center - Vector2(prop_size.x * 0.5, prop_size.y) - camera) * p_scale, prop_size * p_scale);
				if (String(state["facing"]) == "left") {
					dest.size.x = -dest.size.x; // Mirrored over the same span, as for the cast.
				}
				canvas->draw_texture_rect_region(sheet, dest, source, _light_tint(bottom_center));
			} else if (i < prop_textures.size() && prop_textures[i].is_valid()) {
				const Size2 prop_size = prop_textures[i]->get_size() * prop_scale;
				canvas->draw_texture_rect(prop_textures[i], Rect2((bottom_center - Vector2(prop_size.x * 0.5, prop_size.y) - camera) * p_scale, prop_size * p_scale));
			}
		}
	};

	draw_layers(false);
	draw_props(false);
	_draw_walkers(p_scale); // Ambience walkers stay behind the cast and the player.
	// Player Size (player_scale; older files' character_scale) scales only the player. Placed cast use
	// only their own scale.
	const real_t player_scale = CLAMP(real_t(area.has("player_scale") ? _get_float(area, "player_scale", 1.0) : _get_float(area, "character_scale", 1.0)), real_t(0.25), real_t(4.0));
	for (KeyValue<String, Actor> &E : actors) {
		if (E.value.visible && _switch_matches(E.value.condition_switch, E.value.condition_on)) {
			_draw_character(_visual_id(E.key), E.value.feet, E.value.facing, E.value.moving, p_scale, E.value.scale, E.value.anim_until > anim_time ? E.value.animation : String(), _light_tint(E.value.feet), E.value.rest.update(E.value.moving, E.value.facing));
		}
	}
	if (player_visible) {
		_draw_character(player_id, player_position, facing, moving, p_scale, player_scale, player_anim_until > anim_time ? player_animation : String(), _light_tint(player_position), player_rest.update(moving, facing));
	}
	draw_layers(true);
	draw_props(true);
	_draw_overheads(p_scale);
	_draw_balloons(p_scale);
	_draw_mood(p_scale);

	if (debug_check->is_pressed()) {
		const real_t floor_y = (_get_int(area, "floor_y", 860) - camera.y) * p_scale;
		canvas->draw_dashed_line(Vector2(0, floor_y), Vector2(canvas->get_size().x, floor_y), Color(1, 0.9, 0.3, 0.6), 1 * EDSCALE, 8 * EDSCALE);
		const char *zone_keys[] = { "exits", "triggers" };
		const Color zone_colors[] = { Color(1.0, 0.6, 0.2), Color(0.75, 0.45, 1.0) };
		for (int k = 0; k < 2; k++) {
			const Array zones = _get_array(area, zone_keys[k]);
			for (int i = 0; i < zones.size(); i++) {
				if (zones[i].get_type() == Variant::DICTIONARY) {
					const Rect2 rect = _get_zone_rect(zones[i]);
					canvas->draw_rect(Rect2((rect.position - camera) * p_scale, rect.size * p_scale), zone_colors[k], false, 1 * EDSCALE);
				}
			}
		}
	}
}

void StudioPlayPage::_draw_map(real_t p_scale) {
	const int tile = MAX(1, _get_int(area, "tile_size", 48));
	const int width = _get_int(area, "width", 50);
	const int height = _get_int(area, "height", 50);
	const real_t cell = tile * p_scale;
	const Vector2 view = _get_view_size();
	const int x0 = CLAMP(int(Math::floor(camera.x / tile)), 0, width);
	const int y0 = CLAMP(int(Math::floor(camera.y / tile)), 0, height);
	const int x1 = CLAMP(int((camera.x + view.x) / tile) + 1, 0, width);
	const int y1 = CLAMP(int((camera.y + view.y) / tile) + 1, 0, height);
	const auto to_screen = [&](const Vector2 &p_world) {
		return (p_world - camera) * p_scale;
	};

	// Visible tile layers, bottom to top.
	const int columns = tileset.is_valid() ? tileset->get_width() / tile : 0;
	const int tile_count = columns > 0 ? columns * (tileset->get_height() / tile) : 0;
	const Array layers = _get_map_layers(area);
	for (int l = 0; l < layers.size(); l++) {
		if (layers[l].get_type() != Variant::DICTIONARY || !_get_bool(layers[l], "visible", true) || tile_count == 0) {
			continue;
		}
		const Array tiles = _get_array(layers[l], "tiles");
		for (int y = y0; y < y1; y++) {
			for (int x = x0; x < x1; x++) {
				const int index = _grid_value(tiles, x, y, -1);
				if (index >= 0 && index < tile_count) {
					canvas->draw_texture_rect_region(tileset, Rect2(to_screen(Vector2(x, y) * tile), Vector2(cell, cell)), Rect2(Vector2(index % columns, index / columns) * tile, Vector2(tile, tile)));
				}
			}
		}
	}

	// Props below the player, cast and the player, then props above the player ("walk behind").
	const Array props = _get_array(area, "props");
	const auto draw_props = [&](bool p_above) {
		for (int i = 0; i < props.size(); i++) {
			if (props[i].get_type() != Variant::DICTIONARY || _get_bool(props[i], "above_player", false) != p_above) {
				continue;
			}
			// The active State Page decides visibility, facing and NPC preset (Stage 4C.5).
			const Dictionary state = _get_prop_state(props[i]);
			if (!bool(state["visible"])) {
				continue;
			}
			const real_t prop_scale = _get_float(props[i], "scale", 1.0);
			const Vector2 bottom_center(_get_int(props[i], "x", 0), _get_int(props[i], "y", 0));
			Ref<Texture2D> sheet;
			Rect2 source;
			if (_get_prop_npc_frame(state, sheet, source)) {
				const Size2 prop_size = source.size * prop_scale;
				canvas->draw_texture_rect_region(sheet, Rect2(to_screen(bottom_center - Vector2(prop_size.x * 0.5, prop_size.y)), prop_size * p_scale), source, _light_tint(bottom_center));
			} else if (i < prop_textures.size() && prop_textures[i].is_valid()) {
				const Size2 prop_size = prop_textures[i]->get_size() * prop_scale;
				canvas->draw_texture_rect(prop_textures[i], Rect2(to_screen(bottom_center - Vector2(prop_size.x * 0.5, prop_size.y)), prop_size * p_scale));
			}
		}
	};
	draw_props(false);
	_draw_walkers(p_scale); // Ambience walkers stay under the cast and the player.
	for (const KeyValue<String, Actor> &E : actors) {
		if (E.value.visible && _switch_matches(E.value.condition_switch, E.value.condition_on)) {
			_draw_character(_visual_id(E.key), E.value.feet, E.value.facing, E.value.moving, p_scale, 1.0, String(), _light_tint(E.value.feet));
		}
	}
	if (player_visible) {
		_draw_character(player_id, player_position, facing, moving, p_scale, 1.0, String(), _light_tint(player_position));
	}
	draw_props(true);
	_draw_overheads(p_scale);
	_draw_balloons(p_scale);
	_draw_mood(p_scale); // Events can blend mood and shader effects on maps too.

	if (debug_check->is_pressed()) {
		const Array collision = _get_array(area, "collision");
		for (int y = y0; y < y1; y++) {
			for (int x = x0; x < x1; x++) {
				if (_grid_value(collision, x, y, 0) != 0) {
					canvas->draw_rect(Rect2(to_screen(Vector2(x, y) * tile), Vector2(cell, cell)), Color(1.0, 0.15, 0.15, 0.3));
				}
			}
		}
		const char *zone_keys[] = { "exits", "triggers" };
		const Color zone_colors[] = { Color(1.0, 0.6, 0.2), Color(0.75, 0.45, 1.0) };
		for (int k = 0; k < 2; k++) {
			const Array zones = _get_array(area, zone_keys[k]);
			for (int i = 0; i < zones.size(); i++) {
				if (zones[i].get_type() == Variant::DICTIONARY) {
					const Rect2 rect = _get_zone_rect(zones[i]);
					canvas->draw_rect(Rect2(to_screen(rect.position), rect.size * p_scale), zone_colors[k], false, 1 * EDSCALE);
				}
			}
		}
	}
}

// Draws a character standing at p_feet (world pixels, bottom-center). Maps use the RPG sheet by
// facing (walk cycle 0-1-2-1, idle on the middle frame); scenes use the story sheet's walk / idle
// animation. Characters without a usable sheet are drawn as a box.
// Milestone 3 Part 2b: the frame picking that used to live in _draw_character, shared with the 3D sprites.
// The frame picking is StudioScene3D::character_frame(), shared with the 3D builder (Milestone 3 QoL).
bool StudioPlayPage::_character_frame(const String &p_character_id, const String &p_facing, bool p_moving, const String &p_animation, bool p_rpg, Ref<Texture2D> &r_texture, Rect2 &r_region, bool &r_mirror, const String &p_side_facing, bool p_rested) const {
	const CharacterVisual *visual = characters.getptr(p_character_id);
	r_mirror = false;
	if (!visual) {
		return false;
	}
	r_texture = p_rpg ? visual->rpg : visual->sprite;
	return StudioScene3D::character_frame(visual->record, r_texture, p_rpg, p_facing, p_moving, p_rpg ? String() : p_animation, anim_time, r_region, r_mirror, p_side_facing, p_rested);
}

void StudioPlayPage::_draw_character(const String &p_character_id, const Vector2 &p_feet, const String &p_facing, bool p_moving, real_t p_scale, real_t p_character_scale, const String &p_animation, const Color &p_modulate, bool p_rested) {
	const Vector2 feet = (p_feet - camera) * p_scale;
	const Size2 box_size = (mode == MODE_MAP ? Size2(1, 1.3) * _get_int(area, "tile_size", 48) : Size2(96, 192) * p_character_scale) * p_scale;
	const Rect2 box(feet - Vector2(box_size.x * 0.5, box_size.y), box_size);
	const Color box_color = p_character_id == player_id ? Color(0.4, 1.0, 0.6, 0.6) : Color(0.35, 0.6, 1.0, 0.6);
	Ref<Texture2D> sheet;
	Rect2 region;
	bool mirror = false;

	if (mode == MODE_MAP) {
		if (!_character_frame(p_character_id, p_facing, p_moving, String(), true, sheet, region, mirror)) {
			canvas->draw_rect(box, box_color);
			return;
		}
		const Size2 size = region.size * p_scale;
		canvas->draw_texture_rect_region(sheet, Rect2(feet - Vector2(size.x * 0.5, size.y), size), region, p_modulate);
		return;
	}

	if (!_character_frame(p_character_id, p_facing, p_moving, p_animation, false, sheet, region, mirror, String(), p_rested)) {
		canvas->draw_rect(box, box_color);
		return;
	}
	const Size2 size = region.size * p_scale * p_character_scale;
	Rect2 dest(feet - Vector2(size.x * 0.5, size.y), size);
	if (mirror) {
		// A negative width draws the frame mirrored. The renderer keeps the position and flips the
		// width back, so the mirrored frame covers the same [x - w / 2, x + w / 2] as facing right.
		dest.size.x = -dest.size.x;
	}
	canvas->draw_texture_rect_region(sheet, dest, region, p_modulate);
}

// A simple stand-in for the area's mood: tint, fog, vignette, glow, and light dust and rain. Starts
// from the area's `mood`; `mood_preset` and `shader` commands blend it (see _init_mood).
void StudioPlayPage::_draw_mood(real_t p_scale) {
	const Size2 size = canvas->get_size();
	const auto amount = [&](const char *p_effect) {
		for (int i = 0; i < int(std_size(PLAY_MOOD_EFFECTS)); i++) {
			if (String(p_effect) == PLAY_MOOD_EFFECTS[i]) {
				return mood_amounts[i];
			}
		}
		return real_t(0);
	};
	const Color tint = mood_tint;
	if (amount("color_grade") > 0) {
		canvas->draw_rect(Rect2(Point2(), size), Color(tint, amount("color_grade") * 0.3));
	}
	if (amount("fog") > 0) {
		canvas->draw_rect(Rect2(Point2(), size), Color(1, 1, 1, amount("fog") * 0.35));
	}
	if (amount("glow") > 0) {
		canvas->draw_rect(Rect2(Point2(), size), Color(1, 1, 0.9, amount("glow") * 0.12));
	}
	if (amount("dust") > 0) {
		for (int i = 0; i < 40; i++) {
			const Vector2 p(Math::fmod(double(i * 197.0 + anim_time * 12.0), double(size.x)), Math::fmod(double(i * 131.0 + anim_time * 6.0), double(size.y)));
			canvas->draw_circle(p, 1.5 * EDSCALE, Color(1, 1, 1, amount("dust") * 0.6));
		}
	}
	if (amount("rain") > 0) {
		for (int i = 0; i < 80; i++) {
			const Vector2 p(Math::fmod(double(i * 157.0 + anim_time * 60.0), double(size.x)), Math::fmod(double(i * 89.0 + anim_time * 900.0 * p_scale), double(size.y)));
			canvas->draw_line(p, p + Vector2(-4, 18) * p_scale * 2, Color(0.75, 0.8, 1.0, amount("rain") * 0.5));
		}
	}
	if (amount("vignette") > 0) {
		// Eight darkening bands toward the edges.
		const real_t band = MIN(size.x, size.y) * 0.03;
		for (int i = 0; i < 8; i++) {
			canvas->draw_rect(Rect2(Vector2(i, i) * band, size - Vector2(i, i) * band * 2), Color(0, 0, 0, amount("vignette") * 0.08), false, band);
		}
	}
}

void StudioPlayPage::_canvas_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid() && mb->is_pressed()) {
		// The first click only takes focus ("Click here to control the player"); later left-clicks act.
		const bool had_focus = canvas->has_focus();
		canvas->grab_focus();
		if (!playing || !had_focus || mb->get_button_index() != MouseButton::LEFT) {
			return;
		}
		if (cutscene_player->is_visible()) {
			if (cutscene_skippable) {
				cutscene_player->stop(); // Like E / Enter / Space.
				_log(TTR("Cutscene skipped."), LOG_FX);
			}
		} else if (dialogue_active) {
			if (!awaiting_choice) {
				_advance(); // Finishes the typing line, else shows the next one; choices stay buttons.
			}
		} else if (mode == MODE_SCENE_3D) {
			_click_interact_3d(mb->get_position());
		} else {
			_click_interact(mb->get_position());
		}
		canvas->accept_event();
		return;
	}
	const Ref<InputEventKey> key = p_event;
	if (!playing || key.is_null() || !key->is_pressed() || key->is_echo()) {
		return;
	}
	const Key code = key->get_keycode();
	click_walk_index = -1;
	if (cutscene_player->is_visible() && (code == Key::E || code == Key::ENTER || code == Key::KP_ENTER || code == Key::SPACE)) {
		if (cutscene_skippable) {
			cutscene_player->stop(); // _update_event_waits() hides it and resumes the event.
			_log(TTR("Cutscene skipped."), LOG_FX);
		}
	} else if (code == Key::ESCAPE && event_choice_active && event_choice_cancel >= 0) {
		_choice_pressed(event_choice_cancel); // Esc picks the choice's cancel option instead of stopping.
	} else if (code == Key::ESCAPE) {
		_stop_pressed();
	} else if (code == Key::E || code == Key::ENTER || code == Key::KP_ENTER || code == Key::SPACE) {
		if (dialogue_active) {
			_advance();
		} else {
			_interact();
		}
	} else if (awaiting_choice && code >= Key::KEY_1 && code <= Key::KEY_9) {
		_choice_pressed(int(code) - int(Key::KEY_1)); // 1-9 pick a choice.
	} else {
		return;
	}
	canvas->accept_event();
}

// ---------------------------------------------------------------------------
// Dialogue (same script rules as the Dialogue tab's preview; @set changes stay for the playtest).

// p_dialogue_id is a Title or an older dialogue ID (a trigger's dialogue_id); see STUDIO_SPEC.md.
// p_lines become a short dialogue: each "<speaker>: <line>" (or the bare line without a speaker), so
// voice tags, [CAMERA: ...] and other inline tags work as in dialogue files.
void StudioPlayPage::_start_quick_talk(const String &p_speaker, const Array &p_lines, const String &p_prop_id) {
	run_lines.clear();
	for (int i = 0; i < p_lines.size(); i++) {
		const String line = p_lines[i].get_type() == Variant::STRING ? String(p_lines[i]).strip_edges() : String();
		if (!line.is_empty()) {
			run_lines.push_back(p_speaker.is_empty() ? line : p_speaker + ": " + line);
		}
	}
	if (run_lines.is_empty()) {
		return;
	}
	run_dialogue_id = vformat("quick talk %s", p_prop_id);
	_log(vformat(TTR("Quick Talk: %s"), p_prop_id), LOG_DIALOGUE);
	run_pc = 0;
	lock_movement = true;
	dialogue_active = true;
	_apply_box(StudioDialogueBoxes::DEFAULT_ID, 0); // Every box opens on the code-drawn DEFAULT.
	dialogue_panel->show();
	_run_until_pause();
}

void StudioPlayPage::_start_dialogue(const String &p_dialogue_id, bool p_skip) {
	placeholder_time = 0;
	skip_to_choice = false;
	Dictionary data;
	const String path = StudioDialogueEditor::find_dialogue_path(p_dialogue_id);
	if (path.is_empty() || !_read_json_dict(path, data)) {
		_log(path.is_empty() ? vformat(TTR("No dialogue \"%s\"."), p_dialogue_id) : vformat(TTR("Can't open %s."), path), LOG_ERROR);
		_show_message(vformat(TTR("(Missing dialogue: %s)"), p_dialogue_id));
		return;
	}
	run_lines.clear();
	const Array script = _get_array(data, "script");
	for (int i = 0; i < script.size(); i++) {
		run_lines.push_back(script[i].get_type() == Variant::STRING ? String(script[i]) : String());
	}
	run_dialogue_id = p_dialogue_id;
	_log(vformat(TTR("Dialogue: %s"), p_dialogue_id), LOG_DIALOGUE);
	run_pc = 0;
	lock_movement = _get_bool(data, "lock_movement", true);
	dialogue_active = true;
	_apply_box(StudioDialogueBoxes::DEFAULT_ID, 0); // Every box opens on the code-drawn DEFAULT.
	dialogue_panel->show();
	if (!p_skip) {
		_run_until_pause();
		return;
	}
	// Skip Dialogue (Test Placeholder): one line saying what would play, then straight to any choice.
	const String title = _get_string(data, "title");
	_clear_choices();
	run_speaker_id = String();
	speaker_label->set_text(String());
	portrait_rect->hide();
	line_text = vformat(TTR("(%s) Plays Here"), title.is_empty() ? p_dialogue_id : title);
	line_events.clear();
	_begin_typing();
	_finish_line();
	placeholder_time = PLACEHOLDER_TIME;
	_log(vformat(TTR("Dialogue %s skipped (test placeholder)."), p_dialogue_id), LOG_DIALOGUE);
}

void StudioPlayPage::_end_placeholder() {
	placeholder_time = 0;
	skip_to_choice = true;
	_run_until_pause(); // @set and @if still apply; it stops at a @choice, else the dialogue ends.
}

// True while an unlocked dialogue is open and nothing else holds the player: its event (if any) only
// waits on it. See STUDIO_SPEC.md, "Lock Movement".
bool StudioPlayPage::_is_free_walk_dialogue() const {
	return dialogue_active && !lock_movement && !awaiting_choice && !event_choice_active && !player_scripted && (event_stack.is_empty() || event_wait == WAIT_DIALOGUE);
}

// Closes an unlocked dialogue the player walked away from. The rest of the event that showed it is
// dropped, so it never runs in the next area.
void StudioPlayPage::_close_free_walk_dialogue(const String &p_reason) {
	if (!dialogue_active || lock_movement) {
		return;
	}
	_log(vformat(TTR("Dialogue %s closed: %s"), run_dialogue_id, p_reason), LOG_DIALOGUE);
	_end_dialogue();
	if (event_wait == WAIT_DIALOGUE && !event_stack.is_empty()) {
		event_stack.clear();
		event_wait = WAIT_NONE;
		event_choice_active = false;
		player_scripted = false;
		_log(TTR("The rest of its event was skipped."), LOG_DIALOGUE);
	}
}

// A screen-edge exit the player walks into while an unlocked dialogue is open. True if it was taken.
bool StudioPlayPage::_check_free_walk_exits() {
	const Array exits = _get_array(area, "exits");
	if (!arrived_door.is_empty()) {
		bool inside = false;
		for (int i = 0; i < exits.size(); i++) {
			inside = inside || (exits[i].get_type() == Variant::DICTIONARY && _get_string(exits[i], "id") == arrived_door && _player_in_zone(exits[i]));
		}
		if (!inside) {
			arrived_door = String();
		}
	}
	for (int i = 0; i < exits.size(); i++) {
		if (exits[i].get_type() == Variant::DICTIONARY && _get_string(exits[i], "type") == "screen_edge" && _get_string(exits[i], "id") != arrived_door && _player_in_zone(exits[i])) {
			_close_free_walk_dialogue(TTR("the player left the area"));
			_take_exit(exits[i]);
			return true;
		}
	}
	return false;
}

// `& <BOX_ID>` (see STUDIO_SPEC.md, "Dialogue boxes"): the dialogue box switches frames for the lines after
// it. DEFAULT, an image-less box or an unknown ID draws the code-drawn box. p_line_number 0: a reset.
void StudioPlayPage::_apply_box(const String &p_id, int p_line_number) {
	const String id = p_id.is_empty() ? String(StudioDialogueBoxes::DEFAULT_ID) : p_id.to_upper();
	dialogue_panel->add_theme_style_override(SceneStringName(panel), StudioDialogueBoxes::style_for(id, box_default_style, EDSCALE));
	StudioRmGlossyScreen::apply(dialogue_panel, id, EDSCALE); // rm-studio only: the RM glossy screen (RM_SCREEN and glossy boxes).
	if (p_line_number > 0 && !StudioDialogueBoxes::is_known(id)) {
		_log(vformat(TTR("%s line %d: no dialogue box \"%s\"; the default box is used."), run_dialogue_id, p_line_number, id), LOG_ERROR);
	}
}

// A one-off box with plain text, for locked exits and missing dialogue.
void StudioPlayPage::_show_message(const String &p_text) {
	run_lines.clear();
	run_pc = 0;
	run_dialogue_id = String();
	lock_movement = true;
	dialogue_active = true;
	_apply_box(StudioDialogueBoxes::DEFAULT_ID, 0); // Every box opens on the code-drawn DEFAULT.
	dialogue_panel->show();
	_clear_choices();
	run_speaker_id = String();
	speaker_label->set_text(String());
	portrait_rect->hide();
	line_text = p_text;
	line_events.clear();
	_begin_typing();
}

void StudioPlayPage::_end_dialogue() {
	if (dialogue_active) {
		interact_block_time = 0.25;
	}
	dialogue_active = false;
	lock_movement = true;
	typing = false;
	awaiting_choice = false;
	placeholder_time = 0;
	skip_to_choice = false;
	auto_wait_ticks = 0;
	type_timer->stop();
	_clear_choices();
	dialogue_panel->hide();
}

void StudioPlayPage::_advance() {
	if (awaiting_choice) {
		return; // Click a choice, or press 1-9.
	}
	if (placeholder_time > 0) {
		_end_placeholder();
		return;
	}
	if (typing) {
		if (!unskippable) {
			_finish_line();
		}
		return;
	}
	auto_wait_ticks = 0;
	_run_until_pause();
}

void StudioPlayPage::_run_until_pause() {
	while (run_pc < run_lines.size()) {
		const int line_number = run_pc + 1;
		const String line = run_lines[run_pc].strip_edges();
		run_pc++;
		if (line.is_empty() || line.begins_with("#") || _is_section_header(line)) {
			continue; // Notes and section headers are for authors only.
		}
		String box_id;
		if (StudioDialogueBoxes::parse_directive(line, box_id)) {
			_apply_box(box_id, line_number);
			continue;
		}
		if (line.begins_with("@set ")) {
			String flag;
			bool value = false;
			if (_parse_flag_assignment(line.substr(5), "=", flag, value)) {
				run_flags[flag] = value;
				_log(vformat(TTR("Switch %s = %s"), flag, value ? "ON" : "OFF"), LOG_STATE);
				_refresh_npc_bindings_3d();
			} else {
				_log(vformat(TTR("%s line %d: can't read \"%s\"."), run_dialogue_id, line_number, line), LOG_ERROR);
			}
			continue;
		}
		if (line.begins_with("@if ")) {
			String flag;
			bool value = false;
			if (!_parse_flag_assignment(line.substr(4), "==", flag, value)) {
				_log(vformat(TTR("%s line %d: can't read \"%s\"."), run_dialogue_id, line_number, line), LOG_ERROR);
				continue;
			}
			if (bool(run_flags.get(flag, false)) != value) {
				_skip_to_endif();
			}
			continue;
		}
		if (line == "@endif") {
			continue;
		}
		if (line.begins_with("@choice")) {
			skip_to_choice = false;
			run_pc--;
			_show_choices();
			return;
		}
		if (line.begins_with("@")) {
			_log(vformat(TTR("%s line %d: unknown %s"), run_dialogue_id, line_number, line), LOG_ERROR);
			continue;
		}
		if (skip_to_choice) {
			continue;
		}
		run_line_number = line_number;
		_start_line(line);
		return;
	}
	_end_dialogue();
}

void StudioPlayPage::_skip_to_endif() {
	int depth = 1;
	while (run_pc < run_lines.size()) {
		const String line = run_lines[run_pc].strip_edges();
		run_pc++;
		if (line.begins_with("@if ")) {
			depth++;
		} else if (line == "@endif" && --depth == 0) {
			return;
		}
	}
}

void StudioPlayPage::_show_choices() {
	pending_choices = Array();
	while (run_pc < run_lines.size()) {
		const String line = run_lines[run_pc].strip_edges();
		if (!line.begins_with("@choice")) {
			break;
		}
		Dictionary choice;
		if (_parse_choice(line, choice)) {
			pending_choices.push_back(choice);
		}
		run_pc++;
	}
	if (pending_choices.is_empty()) {
		_run_until_pause();
		return;
	}
	_clear_choices();
	for (int i = 0; i < pending_choices.size(); i++) {
		Button *button = memnew(Button);
		button->set_text(vformat("%d. %s", i + 1, String(Dictionary(pending_choices[i])["label"])));
		button->set_h_size_flags(SIZE_EXPAND_FILL);
		button->set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
		button->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART); // Long choices wrap instead of widening the box.
		_strip_focus_rings(button, false); // Keep keyboard focus on the game view, with no focus ring.
		button->connect(SceneStringName(pressed), callable_mp(this, &StudioPlayPage::_choice_pressed).bind(i));
		choice_box->add_child(button);
	}
	awaiting_choice = true;
}

void StudioPlayPage::_choice_pressed(int p_index) {
	if (!awaiting_choice || p_index < 0 || p_index >= pending_choices.size()) {
		return;
	}
	if (event_choice_active) {
		_event_choice_picked(p_index);
		return;
	}
	const Dictionary choice = pending_choices[p_index];
	const String flag = choice["flag"];
	if (!flag.is_empty()) {
		run_flags[flag] = choice["value"];
		_refresh_npc_bindings_3d();
		_log(vformat(TTR("Choice \"%s\": switch %s = %s"), String(choice["label"]), flag, bool(choice["value"]) ? "ON" : "OFF"), LOG_STATE);
	}
	_clear_choices();
	awaiting_choice = false;
	canvas->grab_focus();
	_run_until_pause();
}

void StudioPlayPage::_clear_choices() {
	for (int i = choice_box->get_child_count() - 1; i >= 0; i--) {
		Node *child = choice_box->get_child(i);
		choice_box->remove_child(child);
		child->queue_free();
	}
}

void StudioPlayPage::_start_line(const String &p_line) {
	String speaker;
	String expression;
	String text;
	_split_dialogue_line(p_line, speaker, expression, text);

	// The speaker matches a character's ID, display name, or the <name> in <installment>_char_<name>.
	run_speaker_id = String();
	const String wanted = speaker.to_lower();
	for (const String &id : character_ids) {
		const String display = _get_string(characters[id].record, "display_name").to_lower();
		if (!wanted.is_empty() && (id.to_lower() == wanted || display == wanted || id.to_lower().ends_with("_char_" + wanted))) {
			run_speaker_id = id;
		}
	}
	const String display_name = run_speaker_id.is_empty() ? speaker : _get_string(characters[run_speaker_id].record, "display_name");
	speaker_label->set_text(display_name.is_empty() ? speaker : display_name);

	line_text = String();
	line_events.clear();
	for (int i = 0; i < text.length(); i++) {
		if (text[i] == ':') {
			const int end = text.find(":", i + 1);
			const String tag = end > i + 1 ? text.substr(i + 1, end - i - 1) : String();
			if (tag.is_valid_ascii_identifier()) {
				TextEvent voice;
				voice.at = line_text.length();
				voice.type = EVENT_VOICE;
				voice.value = tag;
				line_events.push_back(voice);
				i = end;
				continue;
			}
		}
		const int close = text[i] == '[' ? text.find("]", i + 1) : -1;
		if (close < 0) {
			line_text += String::chr(text[i]);
			continue;
		}
		const String tag = text.substr(i + 1, close - i - 1).strip_edges();
		const String upper = tag.to_upper();
		TextEvent event;
		event.at = line_text.length();
		if (upper.begins_with("WAIT") && upper.substr(4).is_valid_int()) {
			event.type = EVENT_WAIT;
			event.value = upper.substr(4);
		} else if (upper.begins_with("TEXT_SPEED") && upper.substr(10).is_valid_int()) {
			event.type = EVENT_SPEED;
			event.value = upper.substr(10);
		} else if (upper == "UNSKIPPABLE") {
			event.type = EVENT_UNSKIPPABLE;
		} else if (upper == "AUTO") {
			event.type = EVENT_AUTO;
		} else if (upper == "THOUGHT") {
			event.type = EVENT_THOUGHT;
		} else if (upper.begins_with("MUSIC:")) {
			event.type = EVENT_MUSIC;
			event.value = tag.substr(6).strip_edges();
		} else if (upper == "FADE_OUT") {
			event.type = EVENT_FADE_OUT;
		} else if (upper == "FADE_IN") {
			event.type = EVENT_FADE_IN;
		} else if (upper.begins_with("SFX:")) {
			event.type = EVENT_SFX;
			event.value = tag.substr(4).strip_edges();
		} else if (upper.begins_with("CAMERA:")) {
			event.type = EVENT_CAMERA;
			event.value = tag.substr(7).strip_edges();
		} else {
			event.type = EVENT_EXPRESSION;
			event.value = tag;
		}
		line_events.push_back(event);
		i = close;
	}

	// First face; a face tag at character 0 replaces it, so neutral never flashes.
	bool leading_expression = false;
	for (const TextEvent &event : line_events) {
		if (event.at > 0) {
			break;
		}
		leading_expression = leading_expression || event.type == EVENT_EXPRESSION;
	}
	portrait_rect->set_visible(!run_speaker_id.is_empty());
	if (!run_speaker_id.is_empty() && (!leading_expression || !expression.is_empty())) {
		_show_portrait(expression);
	}
	_begin_typing();
}

void StudioPlayPage::_begin_typing() {
	bool thought = false;
	for (const TextEvent &event : line_events) {
		thought = thought || event.type == EVENT_THOUGHT;
	}
	_set_thought_style(thought);
	next_event = 0;
	revealed = 0;
	ticks_per_char = SPEED_FRAMES[DEFAULT_SPEED - 1];
	chars_per_tick = SPEED_CHARS[DEFAULT_SPEED - 1];
	tick_counter = 0;
	wait_ticks = 0;
	unskippable = false;
	auto_advance = false;
	auto_wait_ticks = 0;
	typing = true;
	text_label->set_text(line_text);
	text_label->set_visible_characters(0);
	_apply_due_events(); // Tags at character 0 apply before the first frame.
	type_timer->start();
}

void StudioPlayPage::_apply_event(const TextEvent &p_event) {
	switch (p_event.type) {
		case EVENT_WAIT:
			wait_ticks = MAX(0, p_event.value.to_int());
			break;
		case EVENT_SPEED: {
			const int level = CLAMP(p_event.value.to_int(), 1, 5);
			ticks_per_char = SPEED_FRAMES[level - 1];
			chars_per_tick = SPEED_CHARS[level - 1];
			tick_counter = 0;
		} break;
		case EVENT_UNSKIPPABLE:
			unskippable = true;
			break;
		case EVENT_AUTO:
			auto_advance = true;
			break;
		case EVENT_THOUGHT:
			break; // Styled for the whole line in _begin_typing().
		case EVENT_EXPRESSION:
			if (!run_speaker_id.is_empty()) {
				_show_portrait(p_event.value);
			}
			break;
		case EVENT_VOICE:
			_play_voice(p_event.value);
			break;
		case EVENT_SFX:
			_play_sfx(_res_path(p_event.value, MUSIC_DIR));
			break;
		case EVENT_MUSIC:
			_play_music(_res_path(p_event.value, MUSIC_DIR));
			break;
		case EVENT_CAMERA:
			_apply_camera_command(p_event.value);
			break;
		case EVENT_FADE_OUT:
			story_fade_color = Color(0, 0, 0);
			story_fade_speed = 1.0 / FADE_TIME;
			story_fade_target = 1;
			break;
		case EVENT_FADE_IN:
			story_fade_speed = 1.0 / FADE_TIME;
			story_fade_target = 0;
			break;
	}
}

// [CAMERA: shake | zoom <factor> | focus <who> | reset], in scenes and maps. The zoom factor
// multiplies the area's camera_zoom; <who> is "player", a character_id or a display name.
void StudioPlayPage::_apply_camera_command(const String &p_command) {
	const String command = p_command.strip_edges();
	const String lower = command.to_lower();
	if (mode == MODE_SCENE_3D) {
		// Milestone 3: the same tags drive the 3D camera director.
		if (lower == "shake") {
			shake_duration = SHAKE_TIME;
			shake_power = 4;
			shake_time = SHAKE_TIME;
		} else if (lower.begins_with("zoom ")) {
			const String factor = command.substr(5).strip_edges();
			if (!factor.is_valid_float()) {
				_log(vformat(TTR("%s line %d: [CAMERA: zoom %s] needs a number."), run_dialogue_id, run_line_number, factor), LOG_ERROR);
				return;
			}
			_camera_zoom_3d(CLAMP(real_t(factor.to_float()), real_t(0.25), real_t(4.0)), TAG_CAMERA_SECONDS_3D);
		} else if (lower.begins_with("focus ")) {
			const String who = _who_key(command.substr(6).strip_edges());
			if (who.is_empty()) {
				_log(vformat(TTR("%s line %d: %s isn't in %s."), run_dialogue_id, run_line_number, command.substr(6).strip_edges(), area_id), LOG_ERROR);
				return;
			}
			_camera_focus_3d(who);
		} else if (lower == "reset") {
			_camera_reset_3d(TAG_CAMERA_SECONDS_3D);
		} else {
			_log(vformat(TTR("%s line %d: unknown camera command %s"), run_dialogue_id, run_line_number, command), LOG_ERROR);
		}
		return;
	}
	if (lower == "shake") {
		shake_duration = SHAKE_TIME;
		shake_power = 4;
		shake_time = SHAKE_TIME;
	} else if (lower.begins_with("zoom ")) {
		const String factor = command.substr(5).strip_edges();
		if (!factor.is_valid_float()) {
			_log(vformat(TTR("%s line %d: [CAMERA: zoom %s] needs a number."), run_dialogue_id, run_line_number, factor), LOG_ERROR);
			return;
		}
		script_zoom_target = CLAMP(real_t(factor.to_float()), real_t(0.25), real_t(4.0));
		zoom_speed = ZOOM_RATE;
	} else if (lower.begins_with("focus ")) {
		const String who = command.substr(6).strip_edges();
		if (who.to_lower() == "player") {
			camera_focus = "player";
			return;
		}
		const String id = _resolve_character(who);
		if (actors.has(id)) {
			camera_focus = id;
			return;
		}
		_log(vformat(TTR("%s line %d: %s isn't in %s."), run_dialogue_id, run_line_number, who, area_id), LOG_ERROR);
	} else if (lower == "reset") {
		zoom_speed = ZOOM_RATE;
		script_zoom_target = 1; // Back to the area's base zoom...
		camera_focus = "player"; // ...centered on the player with the area's base offsets.
	} else {
		_log(vformat(TTR("%s line %d: unknown camera command %s"), run_dialogue_id, run_line_number, command), LOG_ERROR);
	}
}

bool StudioPlayPage::_apply_due_events() {
	while (next_event < line_events.size() && line_events[next_event].at <= revealed) {
		const TextEvent event = line_events[next_event];
		next_event++;
		_apply_event(event);
		if (event.type == EVENT_WAIT && wait_ticks > 0) {
			return true;
		}
	}
	return false;
}

void StudioPlayPage::_finish_line() {
	// Skipping applies the remaining tags at once, except pauses and voice snippets.
	for (; next_event < line_events.size(); next_event++) {
		const TextEventType type = line_events[next_event].type;
		if (type != EVENT_WAIT && type != EVENT_VOICE) {
			_apply_event(line_events[next_event]);
		}
	}
	revealed = line_text.length();
	text_label->set_visible_characters(-1);
	typing = false;
	if (auto_advance) {
		auto_wait_ticks = AUTO_DELAY_FRAMES;
		type_timer->start();
	} else {
		type_timer->stop();
	}
}

void StudioPlayPage::_type_tick() {
	if (!typing) {
		if (auto_wait_ticks > 0) {
			auto_wait_ticks--;
			if (auto_wait_ticks == 0) {
				_run_until_pause(); // [AUTO]
			}
		} else {
			type_timer->stop();
		}
		return;
	}
	if (wait_ticks > 0) {
		wait_ticks--;
		return;
	}
	if (_apply_due_events()) {
		return;
	}
	if (revealed >= line_text.length()) {
		_finish_line();
		return;
	}
	tick_counter++;
	if (tick_counter < ticks_per_char) {
		return;
	}
	tick_counter = 0;
	for (int i = 0; i < chars_per_tick && revealed < line_text.length(); i++) {
		revealed++;
		if (_apply_due_events()) {
			break;
		}
	}
	text_label->set_visible_characters(revealed);
}

void StudioPlayPage::_show_portrait(const String &p_expression) {
	const CharacterVisual *visual = characters.getptr(run_speaker_id);
	if (!visual || visual->portrait.is_null()) {
		portrait_rect->hide();
		return;
	}
	const Dictionary expressions = _get_dict(visual->record, "expressions");
	const String wanted = p_expression.is_empty() ? String("neutral") : p_expression.to_lower();
	int slot = -1;
	const Array names = expressions.keys();
	for (int i = 0; i < names.size(); i++) {
		if (String(names[i]).to_lower() == wanted) {
			slot = expressions[names[i]];
		}
	}
	if (slot < 0) {
		if (!p_expression.is_empty()) {
			return; // Unknown face: keep the current one.
		}
		slot = 0;
	}
	// The record's own grid (Characters tab, Portraits & Voices); MZ's 2 x 4 when it has none.
	const int portrait_columns = CLAMP(_get_int(visual->record, "portrait_columns", DEFAULT_PORTRAIT_COLUMNS), 1, 8);
	const int portrait_rows = CLAMP(_get_int(visual->record, "portrait_rows", DEFAULT_PORTRAIT_ROWS), 1, 8);
	const Size2 cell(visual->portrait->get_width() / portrait_columns, visual->portrait->get_height() / portrait_rows);
	portrait_atlas->set_atlas(visual->portrait);
	portrait_atlas->set_region(Rect2(Vector2(slot % portrait_columns, slot / portrait_columns) * cell, cell));
	portrait_rect->set_texture(portrait_atlas);
	portrait_rect->show();
}

void StudioPlayPage::_play_voice(const String &p_tag) {
	const CharacterVisual *visual = characters.getptr(run_speaker_id);
	if (!visual) {
		return;
	}
	const Dictionary voices = _get_dict(visual->record, "voices");
	String path;
	const Array tags = voices.keys();
	for (int i = 0; i < tags.size(); i++) {
		if (String(tags[i]).to_lower() == p_tag.to_lower()) {
			path = _get_string(voices, tags[i]);
		}
	}
	const Ref<AudioStream> stream = _load_audio(path);
	if (stream.is_null()) {
		_log(vformat(TTR("%s line %d: no voice :%s:"), run_dialogue_id, run_line_number, p_tag), LOG_ERROR);
		return;
	}
	voice_player->stop(); // One voice channel: a new snippet replaces the last.
	voice_player->set_stream(stream);
	voice_player->play();
}

void StudioPlayPage::_set_thought_style(bool p_thought) {
	text_label->remove_theme_font_override(SceneStringName(font));
	if (!p_thought) {
		text_label->add_theme_color_override(SceneStringName(font_color), Color(1, 1, 1));
		return;
	}
	if (thought_font.is_null()) {
		thought_font.instantiate();
		thought_font->set_variation_transform(Transform2D(1.0, 0.2, 0.0, 1.0, 0.0, 0.0));
	}
	thought_font->set_base_font(text_label->get_theme_font(SceneStringName(font)));
	text_label->add_theme_font_override(SceneStringName(font), thought_font);
	text_label->add_theme_color_override(SceneStringName(font_color), Color(0.75, 0.8, 0.95, 0.75));
}

// ---------------------------------------------------------------------------
// Events: res://events/<event_id>.json, run one command at a time (see STUDIO_SPEC.md, "Event format
// decisions"). Commands that wait pause the event until _update_event_waits() sees them finish.

// Pushes an event (p_common: a Run Common Event) onto the stack. False if it can't run.
bool StudioPlayPage::_start_event(const String &p_event_id, bool p_common) {
	if (p_common) {
		for (const EventFrame &frame : event_stack) {
			if (frame.event_id == p_event_id) {
				_log(vformat(TTR("Event %s can't run itself; skipped."), p_event_id), LOG_ERROR);
				return false;
			}
		}
		if (event_stack.size() >= MAX_EVENT_DEPTH) {
			_log(vformat(TTR("Common events nested too deep; %s skipped."), p_event_id), LOG_ERROR);
			return false;
		}
	}
	Dictionary data;
	const String path = String(EVENTS_DIR).path_join(p_event_id + ".json");
	if (!_read_json_dict(path, data)) {
		_log(vformat(TTR("Missing event: %s"), path), LOG_ERROR);
		return false;
	}
	EventFrame frame;
	frame.event_id = p_event_id;
	frame.commands = _get_array(data, "commands");
	event_stack.push_back(frame);
	if (p_common) {
		_log(vformat(TTR("Common event: %s"), p_event_id), LOG_WORLD);
	}
	return true;
}

// Runs commands until one waits or the event ends.
void StudioPlayPage::_run_event() {
	int budget = EVENT_COMMANDS_PER_FRAME;
	while (!event_stack.is_empty() && event_wait == WAIT_NONE && fade_state == FADE_NONE && playing) {
		if (budget-- <= 0) {
			return; // Carry on next frame, so an event that never waits can't freeze the editor.
		}
		const int top = event_stack.size() - 1;
		if (event_stack[top].pc >= event_stack[top].commands.size()) {
			event_stack.remove_at(top); // A finished common event returns to its caller.
			if (event_stack.is_empty()) {
				_event_finished();
			}
			continue;
		}
		const int index = event_stack[top].pc;
		event_stack.write[top].pc++;
		const Variant entry = event_stack[top].commands[index];
		_exec_command(entry.get_type() == Variant::DICTIONARY ? Dictionary(entry) : Dictionary(), index);
	}
}

void StudioPlayPage::_event_finished() {
	event_wait = WAIT_NONE;
	player_scripted = false;
	// on_enter triggers of an area a change_area brought us to.
	const Array queued = queued_triggers;
	queued_triggers = Array();
	for (int i = 0; i < queued.size() && event_stack.is_empty() && !dialogue_active; i++) {
		_fire_trigger(queued[i], false);
	}
}

// "player" (said as such, or left empty), else the actor of a placed NPC named by object ID, character ID or
// display name, else empty. A character ID never means the player, even when the player looks like it.
String StudioPlayPage::_who_key(const String &p_who) {
	const String who = p_who.strip_edges();
	if (who.is_empty() || who.to_lower() == "player") {
		return "player";
	}
	if (mode == MODE_SCENE_3D) {
		const String *handle = object_character_3d.getptr(who);
		if (handle && actors.has(*handle)) {
			return *handle;
		}
	}
	const String id = _resolve_character(who);
	if (actors.has(id)) {
		return id;
	}
	if (mode == MODE_SCENE_3D) {
		const Array objects = _get_array(area, "objects");
		for (const Npc3D &npc : npcs_3d) {
			if (npc.index < objects.size() && _get_string(objects[npc.index], "display_name").nocasecmp_to(who) == 0) {
				return npc.handle;
			}
		}
	}
	if (id == player_id) {
		_log(vformat(TTR("%s has no NPC here. Use \"player\" to mean the player."), who), LOG_INFO);
	}
	return String();
}

bool StudioPlayPage::_switch_matches(const String &p_switch, bool p_on) const {
	if (p_switch.is_empty()) {
		return true;
	}
	const Variant value = run_flags.get(p_switch, false);
	return (value.get_type() == Variant::BOOL && bool(value)) == p_on;
}

bool StudioPlayPage::_condition_met(const Dictionary &p_entity) const {
	return _switch_matches(_get_string(p_entity, "condition_switch"), _get_string(p_entity, "condition_state") != "off");
}

bool StudioPlayPage::_evaluate_condition(const Dictionary &p_command) const {
	const String kind = _get_string(p_command, "kind");
	const String key = _get_string(p_command, "key");
	const String op = _get_string(p_command, "op");
	const String value = String(p_command.get("value", "")).strip_edges();
	if (kind == "flag" || kind == "quest") {
		// Flags compare true / false; quests compare their state ("started", "complete", "failed", ...).
		const String current = kind == "flag" ? (bool(run_flags.get(key, false)) ? String("true") : String("false")) : String(run_quests.get(key, "")).get_slicec(':', 0);
		const bool equal = current == value.to_lower();
		return op == "!=" ? !equal : equal;
	}
	const int current = kind == "item" ? int(run_items.get(key, 0)) : int(run_counters.get(key, 0));
	const int wanted = value.to_int();
	if (op == "!=") {
		return current != wanted;
	} else if (op == ">=") {
		return current >= wanted;
	} else if (op == "<=") {
		return current <= wanted;
	} else if (op == ">") {
		return current > wanted;
	} else if (op == "<") {
		return current < wanted;
	}
	return current == wanted;
}

void StudioPlayPage::_exec_command(const Dictionary &p_command, int p_index) {
	const int top = event_stack.size() - 1;
	const Array commands = event_stack[top].commands;
	const String cmd = _get_string(p_command, "cmd");
	const real_t frames_time = MAX(0, _get_int(p_command, "frames", 0)) / real_t(PREVIEW_FPS);

	// Milestone 3: camera and movement commands in 3D areas; Camera Move / Follow only exist there.
	if (mode == MODE_SCENE_3D && _exec_command_3d(p_command, cmd, frames_time)) {
		return;
	}
	if ((cmd == "camera_move" || cmd == "camera_follow" || cmd == "camera_zoom_3d" || cmd == "weather_3d" || cmd == "set_movement_3d") && mode != MODE_SCENE_3D) {
		_log(vformat(TTR("%s only works in 3D scenes and maps; skipped in %s."), cmd, area_id), LOG_INFO);
		return;
	}

	// Flow control.
	if (cmd == "if") {
		if (!_evaluate_condition(p_command)) {
			const int else_row = _event_find_branch(commands, p_index, "else", -1);
			event_stack.write[top].pc = else_row >= 0 ? else_row + 1 : _event_block_end(commands, p_index) + 1;
		}
	} else if (StudioRmEvents::is_rm_command(cmd)) {
		// rm-studio only: Play has no /root/RMSurvival. rm_if_condition takes its Else branch (or skips the block).
		if (cmd == "rm_if_condition") {
			const int else_row = _event_find_branch(commands, p_index, "else", -1);
			event_stack.write[top].pc = else_row >= 0 ? else_row + 1 : _event_block_end(commands, p_index) + 1;
		}
		_log(vformat(TTR("Reality's Mirage %s%s: runs in the game only; %s."), cmd, StudioRmEvents::describe(p_command), cmd == "rm_if_condition" ? TTR("taking Else") : TTR("skipped")), LOG_INFO);
	} else if (cmd == "else" || cmd == "when") {
		// Reached by finishing the branch above it: skip the rest of the block.
		const int head = _event_find_head(commands, p_index);
		event_stack.write[top].pc = head >= 0 ? _event_block_end(commands, head) + 1 : p_index + 1;
	} else if (cmd == "random_branch") {
		// Random Branch (Stage 4D Part 2): picks a When by weight; a zero total skips the block.
		const int count = CLAMP(_get_int(p_command, "branches", 2), 2, 4);
		int weights[4] = {};
		int total = 0;
		for (int b = 0; b < count; b++) {
			weights[b] = MAX(0, _get_int(p_command, vformat("weight_%d", b + 1), 50));
			total += weights[b];
		}
		int pick = -1;
		if (total > 0) {
			int roll = int(Math::rand() % uint32_t(total));
			for (int b = 0; b < count && pick < 0; b++) {
				if (roll < weights[b]) {
					pick = b;
				}
				roll -= weights[b];
			}
		}
		const int when_row = pick >= 0 ? _event_find_branch(commands, p_index, "when", pick) : -1;
		event_stack.write[top].pc = when_row >= 0 ? when_row + 1 : _event_block_end(commands, p_index) + 1;
		_log(pick >= 0 ? vformat(TTR("Random Branch: branch %d of %d"), pick + 1, count) : TTR("Random Branch: every weight is 0; skipped."), LOG_WORLD);
	} else if (cmd == "end" || cmd == "comment") {
		// Nothing to do.
	} else if (cmd == "stop") {
		event_stack.remove_at(top); // Ends this event; a common event returns to its caller.
		if (event_stack.is_empty()) {
			_event_finished();
		}
	} else if (cmd == "common_event") {
		_start_event(_get_string(p_command, "event_id"), true);
	} else if (cmd == "wait") {
		event_wait_time = MAX(1, _get_int(p_command, "frames", 60)) / real_t(PREVIEW_FPS);
		event_wait = WAIT_TIME;

		// Dialogue & Text.
	} else if (cmd == "dialogue") {
		const String title = _get_string(p_command, "title");
		if (title.is_empty()) {
			_log(TTR("Text command without a Title; skipped."), LOG_ERROR);
			return;
		}
		_start_dialogue(title, Dictionary(p_command).get("skip_dialogue", false).booleanize());
		if (dialogue_active) {
			event_wait = WAIT_DIALOGUE;
			const Variant lock = Dictionary(p_command).get("lock_movement", Variant());
			if (lock.get_type() == Variant::BOOL) {
				lock_movement = lock;
			}
			if (!lock_movement) {
				_log(vformat(TTR("Dialogue %s: the player can walk (Lock Movement off)."), title), LOG_DIALOGUE);
			}
		}
	} else if (cmd == "quick_talk") {
		// A prop's Quick Talk (Stage 4C.5): its lines, without a dialogue file.
		_start_quick_talk(_get_string(p_command, "speaker"), _get_array(p_command, "lines"), _get_string(p_command, "prop"));
		if (dialogue_active) {
			event_wait = WAIT_DIALOGUE;
		}
	} else if (cmd == "choice") {
		const Array options = _get_array(p_command, "options");
		if (options.is_empty()) {
			event_stack.write[top].pc = _event_block_end(commands, p_index) + 1;
			return;
		}
		event_choice_head = p_index;
		_show_event_choice(options, _get_int(p_command, "cancel", -1));
		event_wait = WAIT_CHOICE;
	} else if (cmd == "bubble") {
		const String who = _who_key(_get_string(p_command, "who"));
		if (who.is_empty()) {
			_log(vformat(TTR("Bubble: %s isn't in %s."), _get_string(p_command, "who"), area_id), LOG_ERROR);
			return;
		}
		Overhead bubble;
		bubble.text = _get_string(p_command, "text");
		bubble.time = MAX(1, _get_int(p_command, "frames", 120)) / real_t(PREVIEW_FPS);
		overheads.insert(who, bubble);

		// Progression & Flags.
	} else if (cmd == "set_flag") {
		const String flag = _get_string(p_command, "flag");
		run_flags[flag] = _get_bool(p_command, "value", true);
		_log(vformat(TTR("Switch %s = %s"), flag, bool(run_flags[flag]) ? "ON" : "OFF"), LOG_STATE);
		_refresh_npc_bindings_3d();
	} else if (cmd == "set_counter") {
		const String counter = _get_string(p_command, "counter");
		const String op = _get_string(p_command, "op");
		const int value = _get_int(p_command, "value", 0);
		const int current = run_counters.get(counter, 0);
		run_counters[counter] = op == "add" ? current + value : (op == "sub" ? current - value : value);
		_log(vformat(TTR("Variable %s = %d"), counter, int(run_counters[counter])), LOG_STATE);
	} else if (cmd == "quest") {
		const String quest = _get_string(p_command, "quest_id");
		const String action = _get_string(p_command, "action");
		const String state = action == "start" ? String("started") : (action == "advance" ? String("advanced:") + _get_string(p_command, "step") : (action == "complete" ? String("complete") : String("failed")));
		run_quests[quest] = state;
		_log(vformat(TTR("Quest %s: %s"), quest, state), LOG_STATE);
	} else if (cmd == "item") {
		const String item = _get_string(p_command, "item_id");
		const int count = MAX(1, _get_int(p_command, "count", 1));
		const int current = run_items.get(item, 0);
		run_items[item] = _get_string(p_command, "action") == "take" ? MAX(0, current - count) : current + count;
		_log(vformat(TTR("Item %s: %d"), item, int(run_items[item])), LOG_STATE);

		// Camera, Mood & Shaders.
	} else if (cmd == "camera_zoom" || cmd == "camera_reset") {
		const real_t target = cmd == "camera_zoom" ? CLAMP(real_t(_get_float(p_command, "factor", 1.0)), real_t(0.25), real_t(4.0)) : real_t(1);
		zoom_speed = frames_time > 0 ? Math::abs(target - script_zoom) / frames_time : real_t(1000);
		script_zoom_target = target;
		if (cmd == "camera_reset") {
			camera_focus = "player";
		}
	} else if (cmd == "camera_focus") {
		const String who = _who_key(_get_string(p_command, "who"));
		if (who.is_empty()) {
			_log(vformat(TTR("Camera focus: %s isn't in %s."), _get_string(p_command, "who"), area_id), LOG_ERROR);
			return;
		}
		camera_focus = who;
	} else if (cmd == "camera_shake") {
		shake_power = CLAMP(_get_int(p_command, "power", 5), 1, 9);
		shake_duration = MAX(real_t(1.0 / PREVIEW_FPS), frames_time);
		shake_time = shake_duration;
	} else if (cmd == "mood_preset") {
		// Built-in and custom presets from the Database; built-ins keep their tint, custom ones tint white.
		const String preset_id = _get_string(p_command, "preset");
		const Dictionary preset = StudioDatabasePage::find_mood_preset(preset_id);
		if (preset.is_empty()) {
			_log(vformat(TTR("No mood preset %s."), preset_id), LOG_ERROR);
			return;
		}
		for (int i = 0; i < 6; i++) {
			const Dictionary effect = _get_dict(preset, PLAY_MOOD_EFFECTS[i]);
			_set_mood_target(i, _get_bool(effect, "enabled", false) ? real_t(_get_float(effect, "amount", 0)) : real_t(0), _get_int(p_command, "frames", 0));
		}
		mood_tint_target = _preset_tint(preset_id);
		_log(vformat(TTR("Mood: %s"), preset_id), LOG_FX);
		mood_tint_rate = frames_time > 0 ? 1.0 / frames_time : real_t(1000);
	} else if (cmd == "shader") {
		const String effect = _get_string(p_command, "effect");
		for (int i = 0; i < 6; i++) {
			if (effect == PLAY_MOOD_EFFECTS[i]) {
				_set_mood_target(i, _get_bool(p_command, "enabled", true) ? CLAMP(real_t(_get_float(p_command, "amount", 0.5)), real_t(0), real_t(1)) : real_t(0), _get_int(p_command, "frames", 0));
			}
		}
	} else if (cmd == "set_light") {
		// Set Light / Ray (Stage 4D Part 2): edits this area's copy of the light or ray until the area changes.
		const String target = _get_string(p_command, "target");
		const bool enabled = _get_bool(p_command, "enabled", true);
		const bool change_color = _get_bool(p_command, "change_color", false);
		const String color_text = _get_string(p_command, "color");
		const real_t intensity = _get_float(p_command, "intensity", -1);
		int found = 0;
		static const char *LIST_KEYS[] = { "lights", "god_rays" };
		for (int l = 0; l < 2; l++) {
			const Array list = _get_array(area, LIST_KEYS[l]);
			for (int i = 0; i < list.size(); i++) {
				if (list[i].get_type() != Variant::DICTIONARY || _get_string(list[i], "id") != target || target.is_empty()) {
					continue;
				}
				Dictionary entry = list[i]; // Shares the area's Dictionary, so drawing sees the change.
				entry["enabled"] = enabled;
				LightBlend blend;
				blend.list = l;
				blend.index = i;
				blend.from = StudioFx::get_color(entry, "color", l == 0 ? Color(1.0, 0.85, 0.6) : Color(1.0, 0.95, 0.75));
				blend.to = change_color && Color::html_is_valid(color_text) ? Color::html(color_text) : blend.from;
				blend.from_intensity = _get_float(entry, "intensity", l == 0 ? 1.0 : 0.7);
				blend.to_intensity = intensity >= 0 ? CLAMP(intensity, real_t(0), real_t(2)) : blend.from_intensity;
				blend.duration = frames_time;
				for (int b = light_blends.size() - 1; b >= 0; b--) {
					if (light_blends[b].list == l && light_blends[b].index == i) {
						light_blends.remove_at(b);
					}
				}
				if (frames_time <= 0) {
					entry["color"] = "#" + blend.to.to_html(false);
					entry["intensity"] = blend.to_intensity;
				} else {
					light_blends.push_back(blend);
				}
				found++;
			}
		}
		if (found == 0) {
			_log(vformat(TTR("Set Light / Ray: no light or god ray \"%s\" in %s."), target, area_id), LOG_ERROR);
			return;
		}
		_log(vformat(TTR("Light %s: %s"), target, enabled ? "ON" : "OFF"), LOG_FX);
	} else if (cmd == "set_atmosphere") {
		// Set Atmosphere (Stage 4D Part 2): blur, heat and grain fade to the new values over `seconds`.
		const real_t seconds = MAX(real_t(0), real_t(_get_float(p_command, "seconds", 1.0)));
		static const char *ATMO_KEYS[] = { "blur", "heat", "grain" };
		for (int a = 0; a < 3; a++) {
			atmo_targets[a] = CLAMP(real_t(_get_float(p_command, ATMO_KEYS[a], 0.0)), real_t(0), real_t(1));
			atmo_rates[a] = seconds <= 0 ? real_t(1e6) : Math::abs(atmo_targets[a] - atmo_values[a]) / seconds;
		}
		_log(vformat(TTR("Atmosphere: blur %s, heat %s, grain %s"), String::num(atmo_targets[0], 2), String::num(atmo_targets[1], 2), String::num(atmo_targets[2], 2)), LOG_FX);
	} else if (StudioScreenLayer::is_screen_command(cmd)) {
		String error;
		const real_t seconds = screen_layer->run(p_command, error);
		if (!error.is_empty()) {
			_log(error, LOG_ERROR);
		} else {
			_log(vformat(TTR("Screen: %s"), cmd), LOG_FX);
		}
		if (_get_bool(p_command, "wait", true) && seconds > 0) {
			event_wait_time = seconds;
			event_wait = WAIT_TIME;
		}
	} else if (cmd == "fade") {
		const bool out = _get_string(p_command, "direction") != "in";
		if (out) {
			story_fade_color = Color::html(_get_string(p_command, "color").is_empty() ? String("#000000") : _get_string(p_command, "color"));
		}
		story_fade_speed = frames_time > 0 ? 1.0 / frames_time : real_t(1000);
		story_fade_target = out ? 1 : 0;
		event_wait = WAIT_FADE;
	} else if (cmd == "tint") {
		const String color_text = _get_string(p_command, "color");
		const Color color = Color::html(color_text.is_empty() ? String("#ffffff") : color_text);
		if (_get_string(p_command, "mode") == "flash") {
			flash_color = color;
			flash_duration = MAX(real_t(1.0 / PREVIEW_FPS), frames_time);
			flash_time = flash_duration;
		} else {
			// A tint stays until the area changes; an opaque color tints at 40% so the scene still shows.
			screen_tint_target = Color(color, color.a >= 1.0 ? 0.4 : color.a);
			screen_tint_rate = frames_time > 0 ? 1.0 / frames_time : real_t(1000);
		}
		if (_get_bool(p_command, "wait", true) && frames_time > 0) {
			event_wait_time = frames_time;
			event_wait = WAIT_TIME;
		}

		// Characters & Movement.
	} else if (cmd == "move" || cmd == "set_position") {
		const String who = _who_key(_get_string(p_command, "who"));
		if (who.is_empty()) {
			_log(vformat(TTR("%s: %s isn't in %s."), cmd, _get_string(p_command, "who"), area_id), LOG_ERROR);
			return;
		}
		Vector2 point = _area_point(_get_int(p_command, "x", 0), _get_int(p_command, "y", 0));
		if (mode == MODE_SCENE) {
			point.x = CLAMP(point.x, real_t(0), MAX(SCENE_VIEW.x, real_t(_get_int(area, "width", 1920))));
		}
		if (cmd == "set_position") {
			String new_facing = _get_string(p_command, "facing");
			if (mode == MODE_SCENE && new_facing != "left" && new_facing != "right") {
				new_facing = String(); // Sidescrollers only face left or right; keep the current facing.
			}
			if (who == "player") {
				player_position = point;
				player_scripted = false;
				facing = new_facing.is_empty() ? facing : new_facing;
				snap_camera = camera_focus == "player";
				if (!new_facing.is_empty()) {
					player_rest.clear();
				}
			} else {
				Actor &actor = actors[who];
				actor.feet = point;
				actor.moving = false;
				actor.facing = new_facing.is_empty() ? actor.facing : new_facing;
				if (!new_facing.is_empty()) {
					actor.rest.clear();
				}
			}
			return;
		}
		const int speed_index = CLAMP(_get_int(p_command, "speed", 3), 1, 6) - 1;
		const real_t walk = mode == MODE_MAP ? MAP_SPEED_TILES * MAX(1, _get_int(area, "tile_size", 48)) : SCENE_SPEED;
		const real_t speed = walk * MOVE_SPEEDS[speed_index] * _speed_multiplier(who);
		if (who == "player") {
			player_target = point;
			player_speed = speed;
			player_scripted = true;
		} else {
			Actor &actor = actors[who];
			actor.target = point;
			actor.speed = speed;
			actor.moving = true;
		}
		if (_get_bool(p_command, "wait", true)) {
			event_wait_who = who;
			event_wait = WAIT_MOVE;
		}
	} else if (cmd == "set_speed") {
		// Milestone 3 QoL: a multiplier of the area's walking speed for "player" or a character, kept across
		// areas (and in save slots) until it's set back to 1. Its Lock Movement is the player's input, whoever
		// the speed is for; a command saved without it leaves the lock as it is.
		const Variant lock = Dictionary(p_command).get("lock_movement", Variant());
		if (lock.get_type() == Variant::BOOL && bool(lock) != input_locked) {
			input_locked = lock;
			_log(input_locked ? TTR("Player movement locked.") : TTR("Player movement unlocked."), LOG_STATE);
		}
		const String who_text = _get_string(p_command, "who").strip_edges();
		String speed_key = "player";
		if (!who_text.is_empty() && who_text.to_lower() != "player") {
			const String *handle = mode == MODE_SCENE_3D ? object_character_3d.getptr(who_text) : nullptr;
			speed_key = handle ? *handle : _resolve_character(who_text);
		}
		const real_t multiplier = CLAMP(real_t(_get_float(p_command, "speed", 1.0)), real_t(0.1), real_t(10.0));
		if (Math::is_equal_approx(multiplier, real_t(1))) {
			speed_multipliers.erase(speed_key);
		} else {
			speed_multipliers[speed_key] = multiplier;
		}
		_log(vformat(TTR("Move speed: %s x%s"), speed_key, String::num(multiplier, 2)), LOG_STATE);
	} else if (cmd == "set_character") {
		// Swap Character Sprite (Phase 2): the player keeps it across areas and in saves, an NPC until the area changes.
		const String wanted = _get_string(p_command, "character_id");
		const String character_id = _resolve_character(wanted);
		if (!characters.has(character_id)) {
			_log(vformat(TTR("Swap Character Sprite: no character \"%s\" in characters.json."), wanted), LOG_ERROR);
			return;
		}
		const String who = _who_key(_get_string(p_command, "who"));
		if (who.is_empty()) {
			_log(vformat(TTR("Swap Character Sprite: %s isn't in %s."), _get_string(p_command, "who"), area_id), LOG_ERROR);
			return;
		}
		if (who == "player") {
			player_id = character_id;
			player_overridden = true;
			player_animation = String();
			if (mode == MODE_SCENE_3D) {
				_build_player_3d();
			}
		} else {
			Actor &actor = actors[who];
			actor.visual_id = character_id;
			actor.animation = String();
			if (mode == MODE_SCENE_3D) {
				const CharacterVisual *visual = characters.getptr(character_id);
				actor.sheet_3d = visual && (visual->sprite.is_valid() || visual->rpg.is_valid());
			}
		}
		if (mode == MODE_SCENE_3D) {
			_sync_sprites_3d();
		}
		_log(vformat(TTR("Character sprite: %s is now %s"), who, character_id), LOG_STATE);
	} else if (cmd == "animation") {
		const String who = _who_key(_get_string(p_command, "who"));
		const String name = _get_string(p_command, "animation");
		if (who.is_empty()) {
			_log(vformat(TTR("Animation: %s isn't in %s."), _get_string(p_command, "who"), area_id), LOG_ERROR);
			return;
		}
		if (mode == MODE_MAP) {
			_log(TTR("Animation commands are for sidescroller sprites; skipped on a map."), LOG_ERROR);
			return;
		}
		// One pass of the animation: its cell count at its fps.
		const CharacterVisual *visual = characters.getptr(_visual_id(who));
		real_t duration = 1.0;
		if (visual) {
			const Array animations = _get_array(visual->record, "animations");
			for (int i = 0; i < animations.size(); i++) {
				if (animations[i].get_type() == Variant::DICTIONARY && _get_string(animations[i], "name") == name) {
					const int cells = _get_animation_cells(animations[i], MAX(1, _get_int(visual->record, "columns", 13))).size();
					duration = real_t(MAX(1, cells)) / MAX(1, _get_int(animations[i], "fps", _get_int(visual->record, "fps", 8)));
				}
			}
		}
		if (who == "player") {
			player_animation = name;
			player_anim_until = anim_time + duration;
		} else {
			actors[who].animation = name;
			actors[who].anim_until = anim_time + duration;
		}
		if (_get_bool(p_command, "wait", false)) {
			event_wait_time = duration;
			event_wait = WAIT_TIME;
		}
	} else if (cmd == "emote") {
		const String who = _who_key(_get_string(p_command, "who"));
		if (who.is_empty()) {
			_log(vformat(TTR("Emote: %s isn't in %s."), _get_string(p_command, "who"), area_id), LOG_ERROR);
			return;
		}
		const String balloon_id = _get_string(p_command, "balloon");
		const Dictionary record = StudioBalloons::find(balloon_id);
		const Ref<Texture2D> texture = record.is_empty() ? Ref<Texture2D>() : StudioBalloons::texture(record);
		if (texture.is_null()) {
			_log(vformat(record.is_empty() ? TTR("Emote: no balloon \"%s\" in the Database.") : TTR("Emote: balloon \"%s\" has no readable texture."), balloon_id), LOG_ERROR);
			return;
		}
		_show_balloon(who, record, texture);
		if (_get_bool(p_command, "wait", true)) {
			event_wait_time = StudioBalloons::duration(record);
			event_wait = WAIT_TIME;
		}
	} else if (cmd == "visibility") {
		const String who = _who_key(_get_string(p_command, "who"));
		if (who == "player") {
			player_visible = _get_bool(p_command, "visible", true);
		} else if (!who.is_empty()) {
			actors[who].visible = _get_bool(p_command, "visible", true);
		}
	} else if (cmd == "ambience") {
		// Set Ambience Crowd: until the area changes. An empty pool, density -1 and behavior "area" keep the area's own.
		ambience_pool_override = _get_string(p_command, "pool");
		ambience_density_override = CLAMP(_get_int(p_command, "density", -1), -1, 20);
		ambience_visible = _get_bool(p_command, "visible", true);
		const String behavior = _get_string(p_command, "behavior");
		ambience_behavior_override = behavior == "area" ? String() : behavior;
		ambience_target_count = -1; // Re-rolled on the next update.
	} else if (cmd == "collision") {
		const String who = _who_key(_get_string(p_command, "who"));
		const bool passable = _get_bool(p_command, "passable", true);
		if (who == "player") {
			player_passable = passable;
		} else if (actors.has(who)) {
			actors[who].passable = passable;
		} else {
			_log(vformat(TTR("Set Collision: %s isn't in %s."), _get_string(p_command, "who"), area_id), LOG_ERROR);
			return;
		}
		if (mode != MODE_MAP) {
			_log(TTR("Set Collision only changes anything on maps; sidescroller scenes have no cast collision."), LOG_INFO);
		}

		// Audio, Cutscenes & Transitions.
	} else if (cmd == "change_area") {
		const String door = _get_string(p_command, "door_id");
		if (door.is_empty() || !_transfer_to_door(door)) {
			_log(vformat(TTR("Change Area: no area has door %s."), door), LOG_ERROR);
			return;
		}
		event_wait = WAIT_TRANSFER;
	} else if (cmd == "music") {
		if (_get_string(p_command, "action") == "fade_out") {
			music_fade_duration = frames_time;
			music_fade_time = frames_time;
			if (frames_time <= 0) {
				music_player->stop();
				current_music = String();
			}
		} else {
			_play_music(_res_path(_get_string(p_command, "path"), MUSIC_DIR));
		}
	} else if (cmd == "sfx") {
		sfx_player->set_volume_db(Math::linear_to_db(MAX(0.0001, _get_float(p_command, "volume", 1.0))));
		_play_sfx(_res_path(_get_string(p_command, "path"), MUSIC_DIR));
	} else if (cmd == "cutscene") {
		const String path = _get_string(p_command, "path");
		if (!_play_video(path, _get_bool(p_command, "skippable", true))) {
			_log(vformat(TTR("Missing cutscene: %s"), path), LOG_ERROR);
			return;
		}
		event_wait = WAIT_CUTSCENE;
	} else if (cmd == "save_screen") {
		_open_save_dialog(true);
		event_wait = WAIT_SAVE_SCREEN;
	} else if (cmd == "minigame" || cmd == "title_screen") {
		_log(vformat(TTR("%s (not playable yet)"), cmd));
	} else if (cmd == "transform_prop") {
		_log(TTR("Transform Prop works in 3D scenes and maps; skipped in this 2D area."), LOG_ERROR); // 3D runs it in _exec_command_3d.
	} else {
		_log(vformat(TTR("Unknown command %s in %s; skipped."), cmd, event_stack[top].event_id), LOG_ERROR);
	}
}

// Ends each wait once what it waits for is done.
void StudioPlayPage::_update_event_waits(double p_delta) {
	switch (event_wait) {
		case WAIT_NONE:
		case WAIT_CHOICE: // _event_choice_picked() resumes it.
			break;
		case WAIT_DIALOGUE:
			if (!dialogue_active) {
				event_wait = WAIT_NONE;
			}
			break;
		case WAIT_TIME:
			event_wait_time -= p_delta;
			if (event_wait_time <= 0) {
				event_wait = WAIT_NONE;
			}
			break;
		case WAIT_MOVE: {
			const Actor *actor = actors.getptr(event_wait_who);
			if (event_wait_who == "player" ? !player_scripted : (!actor || !actor->moving)) {
				event_wait = WAIT_NONE;
			}
		} break;
		case WAIT_FADE:
			if (story_fade == story_fade_target) {
				event_wait = WAIT_NONE;
			}
			break;
		case WAIT_TRANSFER:
			if (fade_state == FADE_NONE) {
				event_wait = WAIT_NONE;
			}
			break;
		case WAIT_CUTSCENE:
			if (!cutscene_player->is_playing()) {
				cutscene_player->hide();
				cutscene_player->set_stream(Ref<VideoStream>());
				event_wait = WAIT_NONE;
			}
			break;
		case WAIT_SAVE_SCREEN:
			if (!save_dialog->is_visible()) {
				save_from_event = false;
				event_wait = WAIT_NONE;
			}
			break;
		case WAIT_CAMERA:
			if (!director.is_moving()) { // A slide or a zoom.
				event_wait = WAIT_NONE;
			}
			break;
		case WAIT_PROP:
			if (!prop_motions_3d.has(event_wait_who)) { // Finished motions are removed.
				event_wait = WAIT_NONE;
			}
			break;
	}
}

// Scripted movement in a straight line (events don't path-find), and overhead timers.
// ---------------------------------------------------------------------------
// Ambience crowd (Stage 4C.5).

// The density range, spawn timer range and behavior: the area's (ambience_density_min / _max, with an
// older single ambience_density for both), then Set Ambience Crowd's overrides.
void StudioPlayPage::_get_ambience_settings(int &r_min, int &r_max, real_t &r_spawn_min, real_t &r_spawn_max, String &r_behavior) const {
	const int legacy = CLAMP(_get_int(area, "ambience_density", 6), 0, 20);
	r_min = CLAMP(_get_int(area, "ambience_density_min", legacy), 0, 20);
	r_max = CLAMP(_get_int(area, "ambience_density_max", legacy), 0, 20);
	if (ambience_density_override >= 0) {
		r_min = ambience_density_override;
		r_max = ambience_density_override;
	}
	if (r_max < r_min) {
		SWAP(r_min, r_max);
	}
	r_spawn_min = CLAMP(real_t(_get_float(area, "ambience_spawn_min", 2.0)), real_t(0.5), real_t(30));
	r_spawn_max = CLAMP(real_t(_get_float(area, "ambience_spawn_max", 6.0)), real_t(0.5), real_t(30));
	if (r_spawn_max < r_spawn_min) {
		SWAP(r_spawn_min, r_spawn_max);
	}
	r_behavior = ambience_behavior_override.is_empty() ? _get_string(area, "ambience_behavior") : ambience_behavior_override;
	if (r_behavior != "pass_through" && r_behavior != "stroll_pause" && r_behavior != "door_to_door") {
		r_behavior = "mixed";
	}
}

String StudioPlayPage::_get_ambience_signature(String &r_pool) const {
	r_pool = ambience_pool_override.is_empty() ? _get_string(area, "ambience_pool") : ambience_pool_override;
	int density_min = 0;
	int density_max = 0;
	real_t spawn_min = 0;
	real_t spawn_max = 0;
	String behavior;
	_get_ambience_settings(density_min, density_max, spawn_min, spawn_max, behavior);
	if ((mode != MODE_SCENE && mode != MODE_MAP) || !ambience_visible || r_pool.is_empty() || density_max <= 0) {
		return String();
	}
	if (!_switch_matches(_get_string(area, "ambience_switch"), _get_string(area, "ambience_state") != "off")) {
		return String();
	}
	return r_pool;
}

void StudioPlayPage::_reset_ambience() {
	walkers.clear();
	ambience_doors.clear();
	ambience_pool_presets.clear();
	ambience_pool_sheets.clear();
	ambience_signature = String();
	ambience_pool_override = String();
	ambience_density_override = -1;
	ambience_behavior_override = String();
	ambience_visible = true;
	ambience_target_count = 0;
	ambience_spawn_timer = 0;
	ambience_fill_now = true;
}

bool StudioPlayPage::_is_walkable(int p_x, int p_y) const {
	if (p_x < 0 || p_y < 0 || p_x >= _get_int(area, "width", 50) || p_y >= _get_int(area, "height", 50)) {
		return false;
	}
	return _grid_value(_get_array(area, "collision"), p_x, p_y, 0) == 0;
}

// Breadth-first search over walkable cells (4 directions). The start cell may be blocked (a walker can
// stand on one); every other cell on the path is walkable. Returns feet positions, without the start.
Vector<Vector2> StudioPlayPage::_find_map_path(const Vector2i &p_from, const Vector2i &p_to) const {
	Vector<Vector2> result;
	const int width = _get_int(area, "width", 50);
	const int height = _get_int(area, "height", 50);
	if (p_from == p_to || p_from.x < 0 || p_from.y < 0 || p_from.x >= width || p_from.y >= height || !_is_walkable(p_to.x, p_to.y)) {
		return result;
	}
	const Array collision = _get_array(area, "collision");
	Vector<int> came_from;
	came_from.resize(width * height);
	came_from.fill(-1);
	Vector<int> queue;
	const int start = p_from.y * width + p_from.x;
	const int goal = p_to.y * width + p_to.x;
	queue.push_back(start);
	came_from.write[start] = start;
	const Vector2i steps[] = { Vector2i(1, 0), Vector2i(-1, 0), Vector2i(0, 1), Vector2i(0, -1) };
	for (int head = 0; head < queue.size() && came_from[goal] < 0; head++) {
		const int cell = queue[head];
		const Vector2i at(cell % width, cell / width);
		for (const Vector2i &step : steps) {
			const Vector2i next = at + step;
			if (next.x < 0 || next.y < 0 || next.x >= width || next.y >= height) {
				continue;
			}
			const int index = next.y * width + next.x;
			if (came_from[index] >= 0 || _grid_value(collision, next.x, next.y, 0) != 0) {
				continue;
			}
			came_from.write[index] = cell;
			queue.push_back(index);
		}
	}
	if (came_from[goal] < 0) {
		return result; // Not reachable.
	}
	Vector<int> cells;
	for (int cell = goal; cell != start; cell = came_from[cell]) {
		cells.push_back(cell);
	}
	for (int i = cells.size() - 1; i >= 0; i--) {
		result.push_back(_area_point(cells[i] % width, cells[i] / width));
	}
	return result;
}

// Stage 4D Part 2 (see STUDIO_SPEC.md, "Ambience crowds"): walkers spawn just outside the camera view
// (or fade in at a door), and only vanish once they're out of view again (or fade out at a door).

// The pool's presets that have a sheet for this mode (story sheet in scenes, RPG sheet on maps).
bool StudioPlayPage::_load_ambience_pool(const String &p_pool) {
	ambience_pool_presets.clear();
	ambience_pool_sheets.clear();
	const bool is_map = mode == MODE_MAP;
	const Array presets = StudioNpc::load_presets();
	HashMap<String, Ref<Texture2D>> loaded;
	for (int i = 0; i < presets.size(); i++) {
		const Dictionary preset = presets[i];
		const String path = _get_string(preset, is_map ? "rpg_sheet" : "story_sheet");
		if (_get_string(preset, "pool") != p_pool || path.is_empty()) {
			continue;
		}
		if (!loaded.has(path)) {
			loaded[path] = StudioNpc::load_sheet(path);
		}
		if (loaded[path].is_valid()) {
			ambience_pool_presets.push_back(preset);
			ambience_pool_sheets.push_back(loaded[path]);
		}
	}
	if (ambience_pool_presets.is_empty()) {
		_log(vformat(TTR("Ambience: pool %s has no NPC presets with a loadable %s sheet."), p_pool, is_map ? TTR("RPG") : TTR("story")), LOG_ERROR);
		return false;
	}
	return true;
}

// Door feet positions: scene doors on the floor line, map doors at their (walkable) center cell.
void StudioPlayPage::_collect_ambience_doors() {
	ambience_doors.clear();
	const Array exits = _get_array(area, "exits");
	const real_t scene_width = MAX(SCENE_VIEW.x, real_t(_get_int(area, "width", 1920)));
	const int floor_y = _get_int(area, "floor_y", 860);
	for (int i = 0; i < exits.size(); i++) {
		if (exits[i].get_type() != Variant::DICTIONARY || _get_string(exits[i], "type") == "screen_edge") {
			continue;
		}
		const Dictionary exit = exits[i];
		if (mode == MODE_MAP) {
			const Vector2i cell(_get_int(exit, "x", 0) + _get_int(exit, "width", 1) / 2, _get_int(exit, "y", 0) + _get_int(exit, "height", 1) / 2);
			if (_is_walkable(cell.x, cell.y)) {
				ambience_doors.push_back(_area_point(cell.x, cell.y));
			}
		} else {
			ambience_doors.push_back(Vector2(CLAMP(_get_zone_rect(exit).get_center().x, real_t(40), scene_width - 40), floor_y));
		}
	}
}

Rect2 StudioPlayPage::_get_view_rect() const {
	return Rect2(camera, _get_view_size());
}

real_t StudioPlayPage::_ambience_margin() const {
	return mode == MODE_MAP ? real_t(MAX(1, _get_int(area, "tile_size", 48))) * real_t(0.75) : real_t(48);
}

static Rect2 _walker_box(const Vector2 &p_feet, const Size2 &p_size) {
	return Rect2(p_feet - Vector2(p_size.x * 0.5, p_size.y), p_size);
}

bool StudioPlayPage::_walker_visible(const Walker &p_walker) const {
	return _get_view_rect().grow(_ambience_margin()).intersects(_walker_box(p_walker.feet, p_walker.size));
}

Vector2i StudioPlayPage::_feet_cell(const Vector2 &p_feet) const {
	const int tile = MAX(1, _get_int(area, "tile_size", 48));
	return Vector2i(int(Math::floor(p_feet.x / tile)), int(Math::floor((p_feet.y - 1) / tile)));
}

// A feet position just outside the view (grown by the margin) for a sprite of p_size. Scenes: p_side -1
// is left of the view, +1 right, 0 either. Maps: a walkable cell beyond the view's left (0), right (1),
// top (2) or bottom (3) edge, p_side -1 for any; false when the whole map fits in the view.
bool StudioPlayPage::_pick_offscreen_point(const Size2 &p_size, int p_side, Vector2 &r_feet) const {
	const Rect2 view = _get_view_rect().grow(_ambience_margin());
	if (mode != MODE_MAP) {
		const int side = p_side != 0 ? p_side : (Math::randf() < 0.5 ? -1 : 1);
		const real_t x = side < 0 ? view.position.x - p_size.x * 0.5 - 8 : view.get_end().x + p_size.x * 0.5 + 8;
		r_feet = Vector2(x, _get_int(area, "floor_y", 860));
		return true;
	}
	const int tile = MAX(1, _get_int(area, "tile_size", 48));
	const int width = _get_int(area, "width", 50);
	const int height = _get_int(area, "height", 50);
	const int x0 = int(Math::floor(view.position.x / tile));
	const int y0 = int(Math::floor(view.position.y / tile));
	const int x1 = int(Math::ceil(view.get_end().x / tile));
	const int y1 = int(Math::ceil(view.get_end().y / tile));
	const int tall = int(Math::ceil(p_size.y / tile)); // Cells the sprite reaches above its feet.
	for (int tries = 0; tries < 80; tries++) {
		const int side = (p_side >= 0 && tries < 40) ? p_side : int(Math::rand() % 4);
		const int depth = 1 + int(Math::rand() % 4);
		Vector2i cell;
		if (side == 0 || side == 1) {
			cell.x = side == 0 ? x0 - depth : x1 + depth - 1;
			cell.y = y0 - 2 + int(Math::rand() % uint32_t(MAX(1, y1 - y0 + 4)));
		} else {
			cell.x = x0 - 2 + int(Math::rand() % uint32_t(MAX(1, x1 - x0 + 4)));
			cell.y = side == 2 ? y0 - depth : y1 + depth - 1 + tall;
		}
		if (cell.x < 0 || cell.y < 0 || cell.x >= width || cell.y >= height || !_is_walkable(cell.x, cell.y)) {
			continue;
		}
		const Vector2 feet = _area_point(cell.x, cell.y);
		if (view.intersects(_walker_box(feet, p_size))) {
			continue;
		}
		r_feet = feet;
		return true;
	}
	return false;
}

// A path out of view, continuing the way the walker heads (exit_dir). False when none can be found.
bool StudioPlayPage::_plan_walker_exit(Walker &r_walker) {
	r_walker.path.clear();
	Vector2 target;
	if (mode != MODE_MAP) {
		const int side = r_walker.exit_dir.x < 0 ? -1 : (r_walker.exit_dir.x > 0 ? 1 : (Math::randf() < 0.5 ? -1 : 1));
		_pick_offscreen_point(r_walker.size, side, target);
		r_walker.path.push_back(Vector2(target.x, r_walker.feet.y));
		r_walker.exit_dir = Vector2(side, 0);
		return true;
	}
	int side = -1;
	if (r_walker.exit_dir != Vector2()) {
		side = Math::abs(r_walker.exit_dir.x) >= Math::abs(r_walker.exit_dir.y) ? (r_walker.exit_dir.x < 0 ? 0 : 1) : (r_walker.exit_dir.y < 0 ? 2 : 3);
	}
	const Vector2i from = _feet_cell(r_walker.feet);
	for (int tries = 0; tries < 6; tries++) {
		if (!_pick_offscreen_point(r_walker.size, tries < 3 ? side : -1, target)) {
			return false;
		}
		const Vector<Vector2> path = _find_map_path(from, _feet_cell(target));
		if (!path.is_empty()) {
			r_walker.path = path;
			return true;
		}
	}
	return false;
}

// stroll_pause's first leg: a spot inside the view (15-85% across), where it stops and looks around.
bool StudioPlayPage::_plan_walker_stroll(Walker &r_walker) {
	r_walker.path.clear();
	const Rect2 view = _get_view_rect();
	if (mode != MODE_MAP) {
		const real_t scene_width = MAX(SCENE_VIEW.x, real_t(_get_int(area, "width", 1920)));
		const real_t x = CLAMP(view.position.x + view.size.x * real_t(Math::random(0.15, 0.85)), real_t(40), scene_width - 40);
		r_walker.path.push_back(Vector2(x, r_walker.feet.y));
		return true;
	}
	const Vector2i from = _feet_cell(r_walker.feet);
	const Vector2i lo = _feet_cell(view.position + view.size * 0.15 + Vector2(0, 1));
	const Vector2i hi = _feet_cell(view.position + view.size * 0.85 + Vector2(0, 1));
	for (int tries = 0; tries < 20; tries++) {
		const Vector2i cell(lo.x + int(Math::rand() % uint32_t(MAX(1, hi.x - lo.x + 1))), lo.y + int(Math::rand() % uint32_t(MAX(1, hi.y - lo.y + 1))));
		if (!_is_walkable(cell.x, cell.y)) {
			continue;
		}
		const Vector<Vector2> path = _find_map_path(from, cell);
		if (!path.is_empty()) {
			r_walker.path = path;
			return true;
		}
	}
	return false;
}

// A new walker from the pool. p_in_place: the area just loaded under its fade, so it starts anywhere
// and heads out from there; otherwise it starts just outside the view (or fades in at a door).
bool StudioPlayPage::_make_walker(Walker &r_walker, bool p_in_place, const String &p_behavior) {
	if (ambience_pool_presets.is_empty()) {
		return false;
	}
	const bool is_map = mode == MODE_MAP;
	const int tile = MAX(1, _get_int(area, "tile_size", 48));
	const int pick = int(Math::rand() % uint32_t(ambience_pool_presets.size()));
	r_walker.preset = ambience_pool_presets[pick];
	r_walker.sheet = ambience_pool_sheets[pick];
	const Vector<Color> tints = StudioNpc::get_tints(r_walker.preset);
	r_walker.tint = tints.is_empty() ? Color(1, 1, 1) : tints[int(Math::rand() % uint32_t(tints.size()))];
	r_walker.scale = Math::random(_get_float(r_walker.preset, "scale_min", 1.0), _get_float(r_walker.preset, "scale_max", 1.0));
	r_walker.phase = Math::randf() * 10.0;
	r_walker.size = StudioNpc::get_idle_rect(r_walker.preset, is_map, is_map ? String("down") : String("right"), r_walker.sheet->get_size()).size * r_walker.scale;
	r_walker.speed = is_map ? real_t(Math::random(1.5, 2.5) * tile) : real_t(Math::random(70.0, 130.0));
	r_walker.facing = is_map ? "down" : "right";

	// The style: the area's, or rolled for "mixed" (door_to_door needs a door).
	int behavior = WALK_PASS_THROUGH;
	if (p_behavior == "stroll_pause") {
		behavior = WALK_STROLL_PAUSE;
	} else if (p_behavior == "door_to_door") {
		behavior = WALK_DOOR_TO_DOOR;
	} else if (p_behavior != "pass_through") {
		const real_t roll = Math::randf();
		behavior = roll < 0.5 ? WALK_PASS_THROUGH : (roll < 0.8 ? WALK_STROLL_PAUSE : WALK_DOOR_TO_DOOR);
	}
	if (behavior == WALK_DOOR_TO_DOOR && ambience_doors.is_empty()) {
		behavior = WALK_PASS_THROUGH;
	}
	r_walker.behavior = behavior;
	r_walker.stage = 1;
	const real_t floor_y = _get_int(area, "floor_y", 860);
	const Vector2 view_center = _get_view_rect().get_center();
	const auto random_door = [&]() { return ambience_doors[int(Math::rand() % uint32_t(ambience_doors.size()))]; };

	if (p_in_place) {
		// Anywhere in the area: it's still black, so nobody sees them appear.
		if (!is_map) {
			const real_t scene_width = MAX(SCENE_VIEW.x, real_t(_get_int(area, "width", 1920)));
			r_walker.feet = Vector2(real_t(Math::random(40.0, double(scene_width - 40))), floor_y);
		} else {
			bool placed = false;
			for (int tries = 0; tries < 200 && !placed; tries++) {
				const Vector2i cell(int(Math::rand() % uint32_t(MAX(1, _get_int(area, "width", 50)))), int(Math::rand() % uint32_t(MAX(1, _get_int(area, "height", 50)))));
				if (_is_walkable(cell.x, cell.y)) {
					r_walker.feet = _area_point(cell.x, cell.y);
					placed = true;
				}
			}
			if (!placed) {
				return false;
			}
		}
		r_walker.pause = Math::randf() * 1.5; // So they don't all set off at once.
		r_walker.exit_dir = is_map ? Vector2(Math::randf() - 0.5, Math::randf() - 0.5) : Vector2(Math::randf() < 0.5 ? -1 : 1, 0);
		if (behavior == WALK_DOOR_TO_DOOR) {
			const Vector2 door = random_door();
			r_walker.fade_at_end = true;
			if (!is_map) {
				r_walker.path.push_back(door);
			} else {
				r_walker.path = _find_map_path(_feet_cell(r_walker.feet), _feet_cell(door));
			}
			if (!r_walker.path.is_empty()) {
				return true;
			}
			r_walker.fade_at_end = false;
		}
		r_walker.behavior = WALK_PASS_THROUGH;
		return _plan_walker_exit(r_walker);
	}

	if (behavior == WALK_DOOR_TO_DOOR && Math::randf() < 0.5) {
		// Out of a door: fades in on the doorway, then walks off out of view.
		r_walker.feet = random_door();
		r_walker.alpha = 0;
		r_walker.fade_rate = 2;
		r_walker.exit_dir = !is_map ? Vector2(Math::randf() < 0.5 ? -1 : 1, 0) : (r_walker.feet - view_center);
		return _plan_walker_exit(r_walker);
	}

	// From just outside the view.
	const int side = !is_map ? (Math::randf() < 0.5 ? -1 : 1) : int(Math::rand() % 4);
	if (!_pick_offscreen_point(r_walker.size, side, r_walker.feet)) {
		// The whole map fits in the view: fade in at a door, or not at all.
		if (ambience_doors.is_empty()) {
			return false;
		}
		r_walker.feet = random_door();
		r_walker.alpha = 0;
		r_walker.fade_rate = 2;
		r_walker.behavior = WALK_PASS_THROUGH;
		r_walker.exit_dir = r_walker.feet - view_center;
		r_walker.fade_at_end = false;
		const Vector2 door = random_door();
		r_walker.path = _find_map_path(_feet_cell(r_walker.feet), _feet_cell(door));
		r_walker.fade_at_end = true;
		return !r_walker.path.is_empty();
	}
	// Heading across the view, toward the opposite side.
	r_walker.exit_dir = !is_map ? Vector2(-side, 0) : (view_center - r_walker.feet);
	switch (behavior) {
		case WALK_STROLL_PAUSE:
			r_walker.stage = 0;
			if (_plan_walker_stroll(r_walker)) {
				return true;
			}
			r_walker.stage = 1;
			r_walker.behavior = WALK_PASS_THROUGH;
			return _plan_walker_exit(r_walker);
		case WALK_DOOR_TO_DOOR: {
			const Vector2 door = random_door();
			r_walker.fade_at_end = true;
			if (!is_map) {
				r_walker.path.push_back(door);
				return true;
			}
			r_walker.path = _find_map_path(_feet_cell(r_walker.feet), _feet_cell(door));
			return !r_walker.path.is_empty();
		}
		default:
			return _plan_walker_exit(r_walker);
	}
}

// One frame of a walker. Returns true when it's gone (out of view, or faded out at a door).
bool StudioPlayPage::_step_walker(Walker &r_walker, double p_delta) {
	const bool is_map = mode == MODE_MAP;
	const bool visible = _walker_visible(r_walker);
	r_walker.offscreen_time = (visible || r_walker.stage == 0) ? real_t(0) : real_t(r_walker.offscreen_time + p_delta);
	if (r_walker.fade_rate != 0) {
		r_walker.alpha = CLAMP(real_t(r_walker.alpha + r_walker.fade_rate * p_delta), real_t(0), real_t(1));
		if (r_walker.fade_rate < 0) {
			return r_walker.alpha <= 0; // Fading out on a doorway: it stands still until gone.
		}
		if (r_walker.alpha >= 1) {
			r_walker.fade_rate = 0;
		}
	}
	if (!visible && (r_walker.leaving || r_walker.offscreen_time > 25)) {
		return true; // Leaving, or walking where the camera isn't for a long time.
	}
	if (r_walker.pause > 0) {
		r_walker.pause -= p_delta;
		if (r_walker.look_time > 0) {
			r_walker.look_time -= p_delta;
			if (r_walker.look_time <= 0) {
				// Looking around while it stands.
				if (!is_map) {
					r_walker.facing = r_walker.facing == "left" ? "right" : "left";
				} else {
					static const char *FACINGS[] = { "down", "left", "right", "up" };
					r_walker.facing = FACINGS[Math::rand() % 4];
				}
				r_walker.look_time = Math::random(0.5, 1.2);
			}
		}
		return false;
	}
	if (r_walker.path.is_empty()) {
		if (r_walker.stage == 0) {
			// stroll_pause: stand for 1-3 seconds, looking around, then head out of view.
			r_walker.stage = 1;
			r_walker.pause = Math::random(1.0, 3.0);
			r_walker.look_time = Math::random(0.4, 1.0);
			if (!_plan_walker_exit(r_walker)) {
				r_walker.fade_rate = -2;
			}
			return false;
		}
		if (r_walker.fade_at_end) {
			r_walker.fade_rate = -2; // Into the doorway.
			return false;
		}
		if (!visible) {
			return true;
		}
		// Its exit spot ended up in view (the camera moved): keep walking out.
		if (!_plan_walker_exit(r_walker)) {
			r_walker.fade_rate = -2;
		}
		return false;
	}
	r_walker.look_time = 0;
	const Vector2 to = r_walker.path[0] - r_walker.feet;
	if (to != Vector2()) {
		r_walker.facing = (!is_map || Math::abs(to.x) > Math::abs(to.y)) ? (to.x < 0 ? "left" : "right") : (to.y < 0 ? "up" : "down");
	}
	const real_t step = r_walker.speed * real_t(p_delta);
	if (to.length() <= step) {
		r_walker.feet = r_walker.path[0];
		r_walker.path.remove_at(0);
	} else {
		r_walker.feet += to.normalized() * step;
	}
	return false;
}

void StudioPlayPage::_update_ambience(double p_delta) {
	if (mode == MODE_SCENE_3D) {
		_update_crowd_3d(p_delta); // Phase 2: crowd zones.
		return;
	}
	String pool;
	const String signature = _get_ambience_signature(pool);
	int density_min = 0;
	int density_max = 0;
	real_t spawn_min = 2;
	real_t spawn_max = 6;
	String behavior;
	_get_ambience_settings(density_min, density_max, spawn_min, spawn_max, behavior);
	if (signature != ambience_signature) {
		// The pool, visibility or Switch condition changed: the walkers out there leave (out of view),
		// and a new crowd builds up from off-screen. Right after an area loads it starts in place.
		ambience_signature = signature;
		for (Walker &walker : walkers) {
			walker.leaving = true;
			if (walker.stage == 0) {
				walker.stage = 1;
				walker.pause = 0;
				if (!_plan_walker_exit(walker)) {
					walker.fade_rate = -2;
				}
			}
		}
		ambience_pool_presets.clear();
		ambience_pool_sheets.clear();
		if (!signature.is_empty() && _load_ambience_pool(pool)) {
			_collect_ambience_doors();
			ambience_target_count = density_min + int(Math::rand() % uint32_t(density_max - density_min + 1));
			if (ambience_fill_now) {
				walkers.clear();
				for (int i = 0; i < ambience_target_count; i++) {
					Walker walker;
					if (_make_walker(walker, true, behavior)) {
						walkers.push_back(walker);
					}
				}
			}
			ambience_spawn_timer = ambience_fill_now ? real_t(Math::random(spawn_min, spawn_max)) : real_t(Math::random(0.3, double(spawn_min)));
		}
	}
	ambience_fill_now = false;

	if (!ambience_signature.is_empty() && !ambience_pool_presets.is_empty()) {
		if (ambience_target_count < 0) {
			ambience_target_count = density_min + int(Math::rand() % uint32_t(density_max - density_min + 1));
		}
		int active = 0;
		for (const Walker &walker : walkers) {
			active += walker.leaving ? 0 : 1;
		}
		if (active < ambience_target_count) {
			ambience_spawn_timer -= p_delta;
			if (ambience_spawn_timer <= 0) {
				Walker walker;
				if (_make_walker(walker, false, behavior)) {
					walkers.push_back(walker);
				}
				ambience_spawn_timer = Math::random(spawn_min, spawn_max);
				// The crowd ebbs and flows within its range.
				ambience_target_count = density_min + int(Math::rand() % uint32_t(density_max - density_min + 1));
			}
		} else if (active > density_max) {
			// A lower density: the extra walkers leave once they're out of view.
			for (int i = 0; i < walkers.size() && active > density_max; i++) {
				if (!walkers[i].leaving) {
					walkers.write[i].leaving = true;
					active--;
				}
			}
		}
	}
	for (int i = walkers.size() - 1; i >= 0; i--) {
		if (_step_walker(walkers.write[i], p_delta)) {
			walkers.remove_at(i);
		}
	}
}

// Walking plays the preset's "walk" animation (walk_<facing> on maps), standing its "idle"; story
// sprites mirror when facing left. Each walker keeps its tint and size, and fades at doorways.
void StudioPlayPage::_draw_walkers(real_t p_scale) {
	const bool is_map = mode == MODE_MAP;
	for (int w = 0; w < walkers.size(); w++) {
		Walker &walker = walkers.write[w];
		if (walker.sheet.is_null() || walker.alpha <= 0) {
			continue;
		}
		const bool walking = walker.pause <= 0 && walker.fade_rate >= 0 && !walker.path.is_empty();
		const String facing = is_map ? walker.facing : String("right");
		const Size2 sheet_size = walker.sheet->get_size();
		const int fps = StudioNpc::get_walk_fps(walker.preset, is_map, facing);
		const Rect2 source = walking ? StudioNpc::get_walk_rect(walker.preset, is_map, facing, sheet_size, int((anim_time + walker.phase) * fps)) : StudioNpc::get_idle_rect(walker.preset, is_map, facing, sheet_size);
		const Size2 size = source.size * walker.scale * p_scale;
		const Vector2 feet = (walker.feet - camera) * p_scale;
		Rect2 dest(feet - Vector2(size.x * 0.5, size.y), size);
		if (!is_map && !walker.rest.update(walking, walker.facing) && walker.facing == "left") {
			dest.size.x = -dest.size.x; // Mirrored over the same span, as for the cast.
		}
		Color modulate = walker.tint * _light_tint(walker.feet);
		modulate.a *= walker.alpha;
		canvas->draw_texture_rect_region(walker.sheet, dest, source, modulate);
	}
}

void StudioPlayPage::_update_actors(double p_delta) {
	const auto step_toward = [&](Vector2 &r_feet, const Vector2 &p_target, real_t p_speed, String &r_facing) {
		const Vector2 offset = p_target - r_feet;
		if (offset.length() > 0.5) {
			if (mode == MODE_MAP) {
				r_facing = Math::abs(offset.x) > Math::abs(offset.y) ? (offset.x < 0 ? "left" : "right") : (offset.y < 0 ? "up" : "down");
			} else if (Math::abs(offset.x) > 0.5) {
				r_facing = offset.x < 0 ? "left" : "right";
			}
		}
		r_feet = r_feet.move_toward(p_target, p_speed * real_t(p_delta));
		return r_feet.distance_to(p_target) < 0.5;
	};
	if (mode == MODE_SCENE_3D) {
		_update_actors_3d(p_delta); // Scripted moves in metres.
	} else {
		if (player_scripted && step_toward(player_position, player_target, player_speed, facing)) {
			player_position = player_target;
			player_scripted = false;
		}
		for (KeyValue<String, Actor> &E : actors) {
			if (E.value.moving && step_toward(E.value.feet, E.value.target, E.value.speed, E.value.facing)) {
				E.value.feet = E.value.target;
				E.value.moving = false;
			}
		}
	}
	Vector<String> expired;
	for (KeyValue<String, Overhead> &E : overheads) {
		E.value.time -= p_delta;
		if (E.value.time <= 0) {
			expired.push_back(E.key);
		}
	}
	for (const String &key : expired) {
		overheads.erase(key);
	}
	_update_balloons(real_t(p_delta));
}

void StudioPlayPage::_show_balloon(const String &p_who_key, const Dictionary &p_record, const Ref<Texture2D> &p_texture) {
	const EmoteBalloon *old = balloons.getptr(p_who_key);
	if (old && old->sprite && world_3d_root) {
		world_3d_root->remove_child(old->sprite);
		old->sprite->queue_free();
	}
	EmoteBalloon balloon;
	balloon.record = p_record;
	balloon.texture = p_texture;
	balloon.duration = StudioBalloons::duration(p_record);
	if (mode == MODE_SCENE_3D && world_3d_root) {
		balloon.sprite = StudioBalloons::make_sprite(p_record);
		if (balloon.sprite) {
			world_3d_root->add_child(balloon.sprite);
		}
	}
	balloons[p_who_key] = balloon;
	if (mode == MODE_SCENE_3D) {
		_sync_balloons_3d();
	}
}

void StudioPlayPage::_update_balloons(real_t p_delta) {
	Vector<String> expired;
	for (KeyValue<String, EmoteBalloon> &E : balloons) {
		E.value.time += p_delta;
		if (E.value.time >= E.value.duration) {
			expired.push_back(E.key);
		}
	}
	for (const String &key : expired) {
		Sprite3D *sprite = balloons[key].sprite;
		if (sprite && world_3d_root) {
			world_3d_root->remove_child(sprite);
			sprite->queue_free();
		}
		balloons.erase(key);
	}
}

void StudioPlayPage::_sync_balloons_3d() {
	for (const KeyValue<String, EmoteBalloon> &E : balloons) {
		if (!E.value.sprite) {
			continue;
		}
		const Node3D *node = player_node_3d;
		bool shown = player_visible;
		Vector3 head = player_position_3d;
		if (E.key != "player") {
			const Actor *actor = actors.getptr(E.key);
			node = actor ? actor->node_3d : nullptr;
			shown = actor && actor->visible && actor->present;
			head = actor ? actor->feet_3d : Vector3();
		}
		E.value.sprite->set_visible(shown);
		head.y += StudioBalloons::character_height(node);
		StudioBalloons::update_sprite(E.value.sprite, E.value.record, E.value.time, head);
	}
}

// Mood and shader blends, the screen tint and flash, and the music fade-out.
void StudioPlayPage::_update_screen_effects(double p_delta) {
	for (int i = 0; i < 6; i++) {
		mood_amounts[i] = Math::move_toward(mood_amounts[i], mood_targets[i], real_t(mood_rates[i] * p_delta));
	}
	const real_t tint_step = MIN(real_t(1), real_t(mood_tint_rate * p_delta));
	mood_tint = mood_tint_rate >= 1000 ? mood_tint_target : mood_tint.lerp(mood_tint_target, tint_step);
	const real_t screen_step = MIN(real_t(1), real_t(screen_tint_rate * p_delta));
	screen_tint = screen_tint_rate >= 1000 ? screen_tint_target : screen_tint.lerp(screen_tint_target, screen_step);
	flash_time = MAX(real_t(0), flash_time - real_t(p_delta));
	for (int a = 0; a < 3; a++) {
		atmo_values[a] = Math::move_toward(atmo_values[a], atmo_targets[a], real_t(atmo_rates[a] * p_delta));
	}
	for (int b = light_blends.size() - 1; b >= 0; b--) {
		LightBlend &blend = light_blends.write[b];
		blend.time += p_delta;
		const real_t t = MIN(real_t(1), blend.time / MAX(real_t(0.001), blend.duration));
		const Array list = _get_array(area, blend.list == 0 ? "lights" : "god_rays");
		if (blend.index >= 0 && blend.index < list.size() && list[blend.index].get_type() == Variant::DICTIONARY) {
			Dictionary entry = list[blend.index];
			entry["color"] = "#" + blend.from.lerp(blend.to, t).to_html(false);
			entry["intensity"] = Math::lerp(blend.from_intensity, blend.to_intensity, t);
		}
		if (t >= 1) {
			light_blends.remove_at(b);
		}
	}
	// Database loop points (Stage 4D Part 2): jump back to loop_start at loop_end, or at the track's end.
	if (!current_music.is_empty() && music_loop && music_fade_time <= 0) {
		if (music_loop_end > music_loop_start && music_player->is_playing() && music_player->get_playback_position() >= music_loop_end) {
			music_player->seek(music_loop_start);
		} else if (!music_player->is_playing()) {
			music_player->play(music_loop_start);
		}
	}
	if (music_fade_time > 0) {
		music_fade_time -= p_delta;
		if (music_fade_time <= 0) {
			music_player->stop();
			music_player->set_volume_db(0);
			current_music = String();
		} else {
			music_player->set_volume_db(Math::linear_to_db(MAX(real_t(0.0001), music_volume * music_fade_time / MAX(real_t(0.0001), music_fade_duration))));
		}
	}
}

// Starts the mood from the area's own `mood`, as the Story tab saved it (maps have none: neutral).
void StudioPlayPage::_init_mood() {
	const Dictionary mood = _get_dict(area, "mood");
	for (int i = 0; i < 6; i++) {
		const Dictionary effect = _get_dict(mood, PLAY_MOOD_EFFECTS[i]);
		mood_amounts[i] = _get_bool(effect, "enabled", false) ? real_t(_get_float(effect, "amount", 0)) : real_t(0);
		mood_targets[i] = mood_amounts[i];
		mood_rates[i] = 0;
	}
	mood_tint = _preset_tint(_get_string(mood, "preset"));
	mood_tint_target = mood_tint;
	mood_tint_rate = 0;
}

void StudioPlayPage::_set_mood_target(int p_effect, real_t p_amount, int p_frames) {
	mood_targets[p_effect] = p_amount;
	const real_t time = MAX(0, p_frames) / real_t(PREVIEW_FPS);
	mood_rates[p_effect] = time > 0 ? Math::abs(p_amount - mood_amounts[p_effect]) / time : real_t(1000);
}

void StudioPlayPage::_show_event_choice(const Array &p_options, int p_cancel) {
	dialogue_active = true;
	lock_movement = true;
	typing = false;
	type_timer->stop();
	_apply_box(StudioDialogueBoxes::DEFAULT_ID, 0); // Every box opens on the code-drawn DEFAULT.
	dialogue_panel->show();
	run_speaker_id = String();
	speaker_label->set_text(String());
	portrait_rect->hide();
	text_label->set_text(String());
	_clear_choices();
	pending_choices = Array();
	for (int i = 0; i < p_options.size(); i++) {
		Dictionary choice;
		choice["label"] = String(p_options[i]);
		choice["flag"] = String();
		choice["value"] = false;
		pending_choices.push_back(choice);
		Button *button = memnew(Button);
		button->set_text(vformat("%d. %s", i + 1, String(p_options[i])));
		button->set_h_size_flags(SIZE_EXPAND_FILL);
		button->set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
		button->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
		_strip_focus_rings(button, false); // Keep keyboard focus on the game view, with no focus ring.
		button->connect(SceneStringName(pressed), callable_mp(this, &StudioPlayPage::_choice_pressed).bind(i));
		choice_box->add_child(button);
	}
	event_choice_cancel = p_cancel >= 0 && p_cancel < p_options.size() ? p_cancel : -1;
	awaiting_choice = true;
	event_choice_active = true;
}

// Continues the event in the picked option's When branch.
void StudioPlayPage::_event_choice_picked(int p_index) {
	awaiting_choice = false;
	event_choice_active = false;
	_end_dialogue();
	canvas->grab_focus();
	_log(vformat(TTR("Choice: %s"), String(Dictionary(pending_choices[p_index])["label"])), LOG_DIALOGUE);
	if (event_stack.is_empty() || event_wait != WAIT_CHOICE) {
		return;
	}
	const int top = event_stack.size() - 1;
	const Array commands = event_stack[top].commands;
	const int when_row = _event_find_branch(commands, event_choice_head, "when", p_index);
	event_stack.write[top].pc = when_row >= 0 ? when_row + 1 : _event_block_end(commands, event_choice_head) + 1;
	event_wait = WAIT_NONE;
}

// Quick Bubbles and Emote Balloons over characters' heads.
void StudioPlayPage::_draw_overheads(real_t p_scale) {
	if (overheads.is_empty()) {
		return;
	}
	const Ref<Font> font = canvas->get_theme_font(SceneStringName(font), SNAME("Label"));
	const int font_size = canvas->get_theme_font_size(SceneStringName(font_size), SNAME("Label"));
	if (font.is_null()) {
		return;
	}
	const real_t player_scale = CLAMP(real_t(area.has("player_scale") ? _get_float(area, "player_scale", 1.0) : _get_float(area, "character_scale", 1.0)), real_t(0.25), real_t(4.0));
	for (const KeyValue<String, Overhead> &E : overheads) {
		Vector2 feet;
		real_t height = 0;
		if (E.key == "player") {
			feet = player_position;
			height = mode == MODE_MAP ? 1.4 * _get_int(area, "tile_size", 48) : 200 * player_scale;
		} else {
			const Actor *actor = actors.getptr(E.key);
			if (!actor || !actor->visible) {
				continue;
			}
			feet = actor->feet;
			height = mode == MODE_MAP ? 1.4 * _get_int(area, "tile_size", 48) : 200 * actor->scale;
		}
		const Vector2 head = (feet - camera - Vector2(0, height)) * p_scale;
		const Size2 text_size = font->get_multiline_string_size(E.value.text, HORIZONTAL_ALIGNMENT_CENTER, 320 * EDSCALE, font_size);
		const Vector2 padding = Vector2(8, 4) * EDSCALE;
		const Rect2 box(head - Vector2(text_size.x * 0.5 + padding.x, text_size.y + padding.y * 2), text_size + padding * 2);
		canvas->draw_rect(box, Color(1, 1, 1, 0.92));
		canvas->draw_rect(box, Color(0.1, 0.1, 0.15), false, 2 * EDSCALE);
		canvas->draw_multiline_string(font, box.position + padding + Vector2(0, font->get_ascent(font_size)), E.value.text, HORIZONTAL_ALIGNMENT_CENTER, text_size.x, font_size, -1, Color(0.1, 0.1, 0.15));
	}
}

// Emote Balloons in scenes and maps (3D areas show them as sprites in the world).
void StudioPlayPage::_draw_balloons(real_t p_scale) {
	const real_t player_scale = CLAMP(real_t(area.has("player_scale") ? _get_float(area, "player_scale", 1.0) : _get_float(area, "character_scale", 1.0)), real_t(0.25), real_t(4.0));
	for (const KeyValue<String, EmoteBalloon> &E : balloons) {
		Vector2 feet = player_position;
		real_t height = mode == MODE_MAP ? 1.4 * _get_int(area, "tile_size", 48) : 200 * player_scale;
		if (E.key != "player") {
			const Actor *actor = actors.getptr(E.key);
			if (!actor || !actor->visible) {
				continue;
			}
			feet = actor->feet;
			height = mode == MODE_MAP ? height : 200 * actor->scale;
		} else if (!player_visible) {
			continue;
		}
		const Rect2 region = StudioBalloons::frame_region(E.value.record, E.value.texture, E.value.time);
		const Vector2 head = (feet - camera - Vector2(0, height)) * p_scale;
		canvas->draw_texture_rect_region(E.value.texture, StudioBalloons::rect_2d(E.value.record, region, head, p_scale), region);
	}
}

// `tint` (stays) and its flash mode (fades out), over the whole view.
void StudioPlayPage::_draw_screen_effects() {
	const Rect2 view(Point2(), canvas->get_size());
	if (screen_tint.a > 0) {
		canvas->draw_rect(view, screen_tint);
	}
	if (flash_time > 0 && flash_duration > 0) {
		canvas->draw_rect(view, Color(flash_color, flash_color.a * (flash_time / flash_duration)));
	}
}

// ---------------------------------------------------------------------------
// Milestone 3 Part 2b: 3D scenes and maps (see STUDIO_SPEC.md, "3D Play"). The area is built by
// StudioScene3D::build into world_3d, behind the canvas; the camera comes from the camera director.

void StudioPlayPage::_clear_world_3d() {
	weather_fx.detach(); // The emitters go with the world.
	if (world_3d) {
		world_3d->set_prop(nullptr); // Frees the area, with the player and NPC nodes in it.
		world_3d->clear_camera_override();
		world_3d->clear_environment_override();
		world_3d->get_camera()->set_attributes(Ref<CameraAttributes>());
		world_3d->set_default_sun_enabled(true);
		world_3d->hide();
	}
	world_3d_root = nullptr;
	player_node_3d = nullptr;
	player_sprite_3d = nullptr;
	spawn_node_3d = nullptr;
	walk_solids_3d.clear();
	moving_props_3d = false;
	player_falling_3d = false;
	npcs_3d.clear();
	walkers_3d.clear(); // Their sprites went with the world.
	balloons.clear(); // So did theirs.
	crowd_timers.clear();
	crowd_sheets.clear();
	crowd_presets = Array();
	crowd_fill_now = true;
	light_blends_3d.clear();
	prop_motions_3d.clear();
	god_rays_3d.clear();
	movement_override_3d = String();
	click_walk_index = -1;
	for (KeyValue<String, Actor> &E : actors) {
		E.value.node_3d = nullptr;
		E.value.sprite_3d = nullptr;
	}
}

bool StudioPlayPage::_enter_area_3d(const String &p_kind, const String &p_id, const String &p_door) {
	actors.clear();
	layer_textures.clear();
	prop_textures.clear();
	tileset.unref();
	walk_solids_3d.clear();
	floor_height_3d = real_t(_get_float(area, "floor_height", 0.0));
	player_falling_3d = false;
	fall_speed_3d = 0;
	movement_override_3d = String(); // Set 3D Movement Mode lasts until the area changes.
	free_movement = _get_string(area, "movement") == "free";
	rpg_sheet_3d = StudioScene3D::uses_rpg_sheet(area); // Milestone 3 QoL: the Sprite Sheet setting.
	walk_speed_3d = CLAMP(real_t(_get_float(area, "walk_speed", 4.2)), real_t(0.1), real_t(50.0));
	walk_slide_3d = StudioScene3D::walk_slide_enabled(area);
	player_ground_snap_3d = StudioScene3D::ground_snap_enabled(area);
	object_start_3d.clear();
	object_character_3d.clear();

	StudioScene3D::BuildOptions build_options;
	build_options.physics = StudioPropBuilder::PHYSICS_ACTIVE; // Dynamic and pushable props simulate.
	world_3d_root = StudioScene3D::build(area, build_options);
	world_3d->set_prop(world_3d_root);
	world_3d->set_environment_override(StudioScene3D::make_environment(area));
	world_3d->get_camera()->set_attributes(StudioScene3D::make_camera_attributes(area));
	world_3d->set_default_sun_enabled(_get_array(area, "lights").is_empty());
	world_3d->show();

	// Objects: the Player Spawn, NPC actors, the solid props and the box around everything.
	Vector3 spawn;
	bool has_spawn = false;
	String spawn_character;
	player_pixel_size = 0.01;
	crowd_presets = StudioNpc::load_presets();
	AABB objects_box;
	bool has_box = false;
	const auto grow_box = [&](const AABB &p_box) {
		if (has_box) {
			objects_box.merge_with(p_box);
		} else {
			objects_box = p_box;
			has_box = true;
		}
	};
	const Array objects = _get_array(area, "objects");
	for (int i = 0; i < objects.size(); i++) {
		if (objects[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary object = objects[i];
		const String kind = _get_string(object, "kind");
		const Vector3 position = StudioScene3D::get_vec3(object, "position");
		Node3D *node = StudioScene3D::find_object_node(world_3d_root, _get_string(object, "id"));
		const AABB box = StudioScene3D::object_transform(object).xform(StudioScene3D::object_local_bounds(object, area));
		if (kind != "crowd_zone_3d" && kind != "reflection_probe" && kind != "decal_3d" && kind != "scatter_3d") {
			grow_box(box);
		}
		object_start_3d[_get_string(object, "id")] = position; // attach_to offsets are measured from here.
		if (kind == "player_spawn") {
			if (!has_spawn) {
				spawn = position;
				has_spawn = true;
				spawn_node_3d = node;
				spawn_character = _get_string(object, "character_id");
				player_pixel_size = real_t(StudioScene3D::sprite_pixel_size(object));
			} else if (node) {
				node->set_visible(false);
			}
		} else if (kind == "npc") {
			// Phase 2: every npc object is listed; _refresh_npc_bindings_3d() picks which one each actor is.
			Npc3D npc;
			npc.index = i;
			npc.object_id = _get_string(object, "id");
			const String character_id = _get_string(object, "character_id");
			npc.handle = character_id.is_empty() ? "object:" + npc.object_id : character_id;
			if (!actors.has(npc.handle)) {
				actors.insert(npc.handle, Actor());
			}
			npcs_3d.push_back(npc);
			object_character_3d[npc.object_id] = npc.handle;
		} else if (kind == "prop_3d" || kind == "tile_3d" || kind == "terrain_3d") {
			StudioScene3D::append_walk_solids(object, walk_solids_3d); // Nothing when has_collision is off, or when it moves.
		}
	}
	walk_static_count_3d = walk_solids_3d.size();
	moving_props_3d = StudioScene3D::has_moving_props(area);
	_update_moving_solids_3d();
	if (!has_spawn) {
		const Dictionary start = _get_dict(area, "start");
		spawn = Vector3(_get_float(start, "x", 0), 0, _get_float(start, "z", 0));
	}

	// Walking limits: the Walk Bounds when they're on, else the box around every object plus 1 m.
	if (_get_bool(area, "use_bounds", false)) {
		const Vector3 corner_a = StudioScene3D::get_vec3(area, "bounds_min", Vector3(-10, -1, -10));
		const Vector3 corner_b = StudioScene3D::get_vec3(area, "bounds_max", Vector3(10, 10, 10));
		const Vector3 low(MIN(corner_a.x, corner_b.x), MIN(corner_a.y, corner_b.y), MIN(corner_a.z, corner_b.z));
		const Vector3 high(MAX(corner_a.x, corner_b.x), MAX(corner_a.y, corner_b.y), MAX(corner_a.z, corner_b.z));
		walk_bounds_3d = AABB(low, high - low);
	} else {
		grow_box(AABB(spawn, Vector3()));
		walk_bounds_3d = objects_box.grow(1.0);
	}

	// Arrival: a door (an exit trigger with that door_id), else an exit's target_position, else the spawn.
	Vector3 arrival = spawn;
	Variant arrival_facing; // Phase 6A: the door's arrival_facing, or the Player Spawn's facing.
	arrived_door = String();
	bool found_door = false;
	for (int i = 0; i < objects.size() && !p_door.is_empty() && !found_door; i++) {
		if (objects[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary object = objects[i];
		if (_get_string(object, "kind") == "trigger_3d" && _get_string(object, "trigger_type") == "exit" && _get_string(object, "door_id") == p_door) {
			const Vector3 door_position = StudioScene3D::get_vec3(object, "position");
			const Vector3 door_size = StudioScene3D::get_vec3(object, "size", Vector3(1, 2, 1));
			arrival = Vector3(door_position.x, door_position.y - door_size.y * 0.5, door_position.z); // The box's floor.
			arrived_door = p_door; // It can't fire until the player steps out of it.
			found_door = true;
			arrival_facing = object.get("arrival_facing", Variant());
		}
	}
	if (!found_door && !(p_door.is_empty() && has_pending_position_3d)) {
		for (int i = 0; i < objects.size(); i++) {
			if (objects[i].get_type() == Variant::DICTIONARY && _get_string(Dictionary(objects[i]), "kind") == "player_spawn") {
				arrival_facing = Dictionary(objects[i]).get("facing", Variant());
				break;
			}
		}
	}
	if (StudioScene3D::is_facing(arrival_facing)) {
		facing = String(arrival_facing);
	}
	if (!p_door.is_empty() && !found_door) {
		_log(vformat(TTR("No door %s in %s; using the Player Spawn."), p_door, p_id), LOG_ERROR);
	} else if (p_door.is_empty() && has_pending_position_3d) {
		arrival = pending_position_3d;
	}
	has_pending_position_3d = false;
	// Settle onto a surface within a step of the arrival point; a bigger drop waits for the first step.
	arrival = StudioScene3D::lift_to_terrain(walk_solids_3d, arrival);
	const StudioScene3D::WalkProbe landing = StudioScene3D::probe_walk(walk_solids_3d, arrival, floor_height_3d);
	if (landing.has_ground && landing.ground >= arrival.y - StudioScene3D::WALK_STEP_HEIGHT) {
		arrival.y = landing.ground;
	}
	player_position_3d = arrival;
	player_target_3d = arrival;
	if (free_movement) {
		facing = (facing == "left" || facing == "right" || facing == "up" || facing == "down") ? facing : String("down");
	} else {
		facing = facing == "left" ? String("left") : String("right");
	}

	// The player's look (Phase 2): the Player Spawn's Character, else the first character, unless swapped.
	if (!player_overridden) {
		const String wanted = spawn_character.is_empty() ? String() : _resolve_character(spawn_character);
		if (characters.has(wanted)) {
			player_id = wanted;
		} else {
			if (!spawn_character.is_empty()) {
				_log(vformat(TTR("Player Spawn: no character \"%s\" in characters.json."), spawn_character), LOG_ERROR);
			}
			player_id = character_ids.is_empty() ? String() : character_ids[0];
		}
	}
	_build_player_3d();
	_refresh_npc_bindings_3d();
	god_rays_3d.clear();
	StudioGodRays::collect(world_3d_root, god_rays_3d); // build() already shortened them.

	// The camera: the scene camera, kept at its offset from the Player Spawn when it follows the player.
	StudioCameraDirector::Shot shot = StudioCameraDirector::scene_camera_shot(area);
	camera_follows_player = _get_bool(area, "camera_follow_player", true);
	camera_follow_offset = shot.position - spawn;
	resume_follow = false;
	shake_time = 0;
	if (camera_follows_player) {
		shot.position = _camera_point_3d("player") + camera_follow_offset;
		director.cut(shot);
		director.set_follow(true, "player", camera_follow_offset, FOLLOW_SMOOTHING_3D);
	} else {
		director.cut(shot);
	}
	_sync_sprites_3d();
	_update_camera_3d(0);

	// Weather: each area starts with its own default; weather_3d lasts until the area changes.
	weather_fx.attach(world_3d_root);
	weather_fx.update(0, _weather_focus_3d());
	weather_fx.set_weather(StudioWeather3D::scene_default(area), 0);

	// Music: an empty "music" keeps the previous area's track playing.
	const String music = _get_string(area, "music");
	if (!music.is_empty()) {
		_play_music(_res_path(music, MUSIC_DIR));
	}
	status_label->set_text(vformat(TTR("Playing 3D %s %s. Move: %s. Interact / advance: E, Enter or Space. Esc stops."), p_kind == "map" ? TTR("map") : TTR("scene"), p_id, free_movement ? TTR("WASD or arrows (relative to the camera)") : TTR("A / D or Left / Right")) + " " + TTR("Click a person or an action trigger to walk to it and use it."));
	// Milestone 3 QoL: autorun triggers are armed on each entry (not when a save slot loads, like 2D autorun)
	// and fire from _check_zones_3d() once the fade has settled and nothing else runs.
	auto_armed.clear();
	for (int i = 0; i < objects.size() && !suppress_on_enter; i++) {
		if (objects[i].get_type() == Variant::DICTIONARY && _get_string(objects[i], "kind") == "trigger_3d" && _get_string(objects[i], "activation") == "autorun") {
			auto_armed.insert(area_id + ":" + _get_string(objects[i], "id"));
		}
	}
	_log(vformat(TTR("Entered %s (%s)"), p_id, found_door ? p_door : TTR("Player Spawn")), LOG_WORLD);
	return true;
}

// ---------------------------------------------------------------------------
// Milestone 3 QoL: speed multipliers, attached triggers, autorun and NPC interactions.

real_t StudioPlayPage::_speed_multiplier(const String &p_who_key) const {
	const real_t *found = speed_multipliers.getptr(p_who_key);
	return found ? *found : real_t(1);
}

Vector3 StudioPlayPage::_attached_position_3d(const String &p_object_id) const {
	if (p_object_id == "player") {
		return player_position_3d;
	}
	const String *handle = object_character_3d.getptr(p_object_id);
	if (handle) {
		const Actor *actor = actors.getptr(*handle);
		if (actor && actor->object_id == p_object_id) {
			return actor->feet_3d;
		}
	}
	const Vector3 *start = object_start_3d.getptr(p_object_id);
	return start ? *start : Vector3();
}

// A trigger with attach_to keeps the offset it had from that object (or the Player Spawn, for "player")
// when the area loaded, and moves with it.
Transform3D StudioPlayPage::_trigger_transform_3d(const Dictionary &p_trigger) const {
	Transform3D xform = StudioScene3D::item_transform(p_trigger);
	const String attach_to = _get_string(p_trigger, "attach_to");
	if (attach_to.is_empty()) {
		return xform;
	}
	Vector3 start;
	bool known = false;
	if (attach_to == "player") {
		const Array objects = _get_array(area, "objects");
		for (int i = 0; i < objects.size() && !known; i++) {
			if (objects[i].get_type() == Variant::DICTIONARY && _get_string(objects[i], "kind") == "player_spawn") {
				start = StudioScene3D::get_vec3(objects[i], "position");
				known = true;
			}
		}
	} else {
		const Vector3 *found = object_start_3d.getptr(attach_to);
		if (found) {
			start = *found;
			known = true;
		}
	}
	if (known) {
		xform.origin += _attached_position_3d(attach_to) - start;
	}
	return xform;
}

// The first armed autorun trigger runs its event (once unless Once is off). True when something started.
bool StudioPlayPage::_check_autorun_3d() {
	if (auto_armed.is_empty()) {
		return false;
	}
	const Array objects = _get_array(area, "objects");
	for (int i = 0; i < objects.size(); i++) {
		if (objects[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary trigger = objects[i];
		const String key = area_id + ":" + _get_string(trigger, "id");
		if (_get_string(trigger, "kind") != "trigger_3d" || !auto_armed.has(key) || !_condition_met(trigger)) {
			continue;
		}
		auto_armed.erase(key);
		if (_get_bool(trigger, "once", true) && fired_triggers.has(key)) {
			continue;
		}
		_log(vformat(TTR("Autorun %s"), _get_string(trigger, "name")), LOG_WORLD);
		_fire_trigger(trigger, false);
		if (dialogue_active || !event_stack.is_empty()) {
			return true;
		}
	}
	return false;
}

// The interact key next to an NPC with an event: the nearest one within its interact_radius (on X and Z).
bool StudioPlayPage::_interact_npc_3d() {
	const Array objects = _get_array(area, "objects");
	int best = -1;
	real_t best_distance = Math::INF;
	for (const Npc3D &npc : npcs_3d) {
		if (!_is_npc_active_3d(npc) || _get_string(objects[npc.index], "event_id").is_empty()) {
			continue;
		}
		const Vector3 where = actors[npc.handle].feet_3d;
		const real_t distance = Vector2(where.x - player_position_3d.x, where.z - player_position_3d.z).length();
		if (distance <= real_t(_get_float(objects[npc.index], "interact_radius", 1.2)) && distance < best_distance) {
			best = npc.index;
			best_distance = distance;
		}
	}
	if (best < 0) {
		return false;
	}
	_fire_trigger(objects[best], false); // id, once (default off for NPCs) and event_id, like a trigger.
	return true;
}

// Side: along X only. Free: on X and Z relative to the camera's direction. The player climbs slopes and
// steps up to 0.45 m and drops off ledges; anything taller blocks the footprint (it slides along it).
// Walking stays inside the walk bounds.
void StudioPlayPage::_move_player_3d(const Vector2 &p_input, double p_delta) {
	if (p_input == Vector2()) {
		return;
	}
	const real_t distance = walk_speed_3d * _speed_multiplier("player") * real_t(p_delta);
	Vector3 step;
	if (free_movement) {
		const Basis basis = director.get_shot().get_transform().basis;
		Vector3 forward = -basis.get_column(2);
		forward.y = 0;
		if (forward.length_squared() < 0.0001) {
			forward = basis.get_column(1); // Looking straight down: the top of the screen is "forward".
			forward.y = 0;
		}
		Vector3 right = basis.get_column(0);
		right.y = 0;
		forward = forward.length_squared() > 0 ? forward.normalized() : Vector3(0, 0, -1);
		right = right.length_squared() > 0 ? right.normalized() : Vector3(1, 0, 0);
		const Vector2 direction = p_input.normalized();
		step = (right * direction.x - forward * direction.y) * distance;
		facing = Math::abs(p_input.x) > Math::abs(p_input.y) ? (p_input.x < 0 ? "left" : "right") : (p_input.y < 0 ? "up" : "down");
	} else {
		step = Vector3(p_input.x * distance, 0, 0);
		facing = p_input.x < 0 ? "left" : "right";
	}
	_try_step_3d(step);
}

bool StudioPlayPage::_try_step_3d(const Vector3 &p_step) {
	const Vector3 start = player_position_3d;
	// Long frames are split up, so a slope is followed and a thin wall can't be skipped.
	const int count = MAX(1, int(Math::ceil(p_step.length() / WALK_SUBSTEP_3D)));
	const Vector3 part = p_step / real_t(count);
	for (int i = 0; i < count; i++) {
		const Vector3 from = player_position_3d;
		const bool stuck = _blocked_3d(from); // Started inside a prop: let the player walk out of it.
		const auto try_move = [&](const Vector3 &p_to) {
			const Vector3 to = _clamp_to_bounds_3d(p_to);
			if (to != from && (player_passable || ((stuck || !_blocked_3d(to)) && !_npc_blocks_3d(from, to)))) {
				player_position_3d = to;
				return true;
			}
			if (moving_props_3d && to != from && !player_passable) {
				StudioScene3D::push_moving_props(world_3d_root, from, to); // Walking into a pushable prop nudges it.
			}
			return false;
		};
		if (!StudioScene3D::walk_substep(walk_solids_3d, from, part, walk_slide_3d && free_movement, floor_height_3d, try_move)) {
			break;
		}
		_follow_ground_3d();
	}
	return player_position_3d != start;
}

// Climbs onto (or snaps down to) a surface within a step of the feet; a bigger drop starts a fall.
void StudioPlayPage::_follow_ground_3d() {
	const StudioScene3D::WalkProbe probe = StudioScene3D::probe_walk(walk_solids_3d, player_position_3d, floor_height_3d);
	if (probe.has_ground && probe.ground >= player_position_3d.y - StudioScene3D::WALK_STEP_HEIGHT - real_t(0.001)) {
		player_position_3d.y = probe.ground;
		player_falling_3d = false;
		fall_speed_3d = 0;
	} else if (probe.has_ground) {
		player_falling_3d = true;
	}
}

void StudioPlayPage::_update_fall_3d(double p_delta) {
	if (!player_falling_3d || player_scripted) {
		return;
	}
	fall_speed_3d += FALL_GRAVITY_3D * real_t(p_delta);
	const real_t next = player_position_3d.y - fall_speed_3d * real_t(p_delta);
	const StudioScene3D::WalkProbe probe = StudioScene3D::probe_walk(walk_solids_3d, player_position_3d, floor_height_3d);
	if (!probe.has_ground || probe.ground >= next) {
		player_position_3d.y = probe.has_ground ? probe.ground : player_position_3d.y;
		player_falling_3d = false;
		fall_speed_3d = 0;
	} else {
		player_position_3d.y = next;
	}
}

Vector3 StudioPlayPage::_weather_focus_3d() const {
	return StudioWeather3D::view_focus(director.get_shot().get_transform(), player_position_3d);
}

// A solid NPC (Passable off, or Set Collision) blocks a 0.5 m footprint; one the player already overlaps
// doesn't, so nobody gets trapped.
bool StudioPlayPage::_npc_blocks_3d(const Vector3 &p_from, const Vector3 &p_to) const {
	for (const KeyValue<String, Actor> &E : actors) {
		const Actor &actor = E.value;
		if (!actor.present || !actor.visible || actor.passable) {
			continue;
		}
		const auto overlaps = [&](const Vector3 &p_feet) {
			const real_t reach = FOOT_RADIUS_3D + real_t(0.25);
			return Math::abs(p_feet.x - actor.feet_3d.x) < reach && Math::abs(p_feet.z - actor.feet_3d.z) < reach && Math::abs(p_feet.y - actor.feet_3d.y) < BODY_HEIGHT_3D;
		};
		if (overlaps(p_to) && !overlaps(p_from)) {
			return true;
		}
	}
	return false;
}

bool StudioPlayPage::_blocked_3d(const Vector3 &p_feet) const {
	return StudioScene3D::probe_walk(walk_solids_3d, p_feet, floor_height_3d).blocked;
}

Vector3 StudioPlayPage::_clamp_to_bounds_3d(const Vector3 &p_feet) const {
	const Vector3 low = walk_bounds_3d.position;
	const Vector3 high = walk_bounds_3d.get_end();
	Vector3 out = p_feet;
	out.x = CLAMP(out.x, low.x, high.x);
	if (free_movement) {
		out.z = CLAMP(out.z, low.z, high.z);
	}
	return out;
}

// The feet (a little above them) inside the trigger's box, with the box's rotation.
bool StudioPlayPage::_in_trigger_3d(const Dictionary &p_trigger, const Vector3 &p_feet) const {
	const Vector3 local = _trigger_transform_3d(p_trigger).affine_inverse().xform(p_feet + Vector3(0, 0.1, 0));
	const Vector3 half = StudioScene3D::get_vec3(p_trigger, "size", Vector3(1, 2, 1)).maxf(0.05) * 0.5;
	return Math::abs(local.x) <= half.x && Math::abs(local.y) <= half.y && Math::abs(local.z) <= half.z;
}

// Touch triggers fire as the player walks in: event triggers (once unless Once is off), exits (not the
// door the player arrived through until they step out of it) and areas (every entry, with their event).
void StudioPlayPage::_check_zones_3d() {
	if (_check_autorun_3d()) {
		return;
	}
	const Array objects = _get_array(area, "objects");
	if (!arrived_door.is_empty()) {
		bool inside = false;
		for (int i = 0; i < objects.size() && !inside; i++) {
			if (objects[i].get_type() == Variant::DICTIONARY) {
				const Dictionary object = objects[i];
				inside = _get_string(object, "kind") == "trigger_3d" && _get_string(object, "door_id") == arrived_door && _in_trigger_3d(object, player_position_3d);
			}
		}
		if (!inside) {
			arrived_door = String();
		}
	}
	for (int i = 0; i < objects.size(); i++) {
		if (objects[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary trigger = objects[i];
		if (_get_string(trigger, "kind") != "trigger_3d") {
			continue;
		}
		const String key = area_id + ":" + _get_string(trigger, "id");
		const String type = _get_string(trigger, "trigger_type");
		if (!_condition_met(trigger)) {
			zones_inside.erase(key); // So it fires if its Switch flips while the player stands in it.
			continue;
		}
		if (!_in_trigger_3d(trigger, player_position_3d)) {
			if (zones_inside.has(key)) {
				zones_inside.erase(key);
				if (type == "area") {
					_log(vformat(TTR("Left area %s"), _get_string(trigger, "name")), LOG_WORLD);
				}
			}
			continue;
		}
		if (zones_inside.has(key)) {
			continue;
		}
		zones_inside.insert(key);
		if (type == "area") {
			_log(vformat(TTR("Entered area %s"), _get_string(trigger, "name")), LOG_WORLD);
			if (!_get_string(trigger, "event_id").is_empty() || !StudioRmGizmos::inline_command(trigger).is_empty()) { // rm-studio only: or rm_cmd.
				_fire_trigger(trigger, true); // Every entry.
			}
		} else if (_get_string(trigger, "activation") == "action" || _get_string(trigger, "activation") == "autorun") {
			continue; // Waits for the interact key, or runs on entry (_check_autorun_3d()).
		} else if (type == "exit") {
			const String door_id = _get_string(trigger, "door_id");
			if (door_id.is_empty() || door_id != arrived_door) {
				_take_exit_3d(trigger);
				return;
			}
		} else if (type == "event") {
			_fire_trigger(trigger, false);
		}
		if (dialogue_active || !event_stack.is_empty() || fade_state != FADE_NONE) {
			return;
		}
	}
}

// E / Enter / Space: an action-key exit or event trigger the player stands in.
bool StudioPlayPage::_interact_3d() {
	const Array objects = _get_array(area, "objects");
	for (int i = 0; i < objects.size(); i++) {
		if (objects[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary trigger = objects[i];
		if (_get_string(trigger, "kind") != "trigger_3d" || _get_string(trigger, "activation") != "action" || !_condition_met(trigger) || !_in_trigger_3d(trigger, player_position_3d)) {
			continue;
		}
		const String type = _get_string(trigger, "trigger_type");
		if (type == "exit") {
			const String door_id = _get_string(trigger, "door_id");
			if (door_id.is_empty() || door_id != arrived_door) {
				_take_exit_3d(trigger);
				return true;
			}
		} else if (type == "event") {
			_fire_trigger(trigger, false);
			return true;
		}
	}
	return _interact_npc_3d(); // Then an NPC with an event within reach (Milestone 3 QoL).
}

// A Target Door (in any scene or map, 2D or 3D), else the Target Scene at its target_position (when set and
// the scene is 3D) or its start.
void StudioPlayPage::_take_exit_3d(const Dictionary &p_exit) {
	if (_get_bool(p_exit, "locked", false)) {
		const String message = _get_string(p_exit, "locked_message");
		_show_message(message.is_empty() ? TTR("It's locked.") : message);
		return;
	}
	String kind;
	String id;
	String door;
	const String target_door = _get_string(p_exit, "target_door");
	if (!target_door.is_empty()) {
		const Array areas = StudioDoors::list_areas();
		const int index = StudioDoors::find_area_of_door(areas, target_door);
		if (index >= 0) {
			kind = Dictionary(areas[index])["kind"];
			id = Dictionary(areas[index])["id"];
			door = target_door;
		} else {
			_log(vformat(TTR("Exit %s: no area has door %s."), _get_string(p_exit, "name"), target_door), LOG_ERROR);
		}
	}
	if (id.is_empty()) {
		id = _get_string(p_exit, "target_scene");
		kind = FileAccess::exists(String(SCENES_DIR).path_join(id + ".json")) ? "scene" : (FileAccess::exists(String(MAPS_DIR).path_join(id + ".json")) ? "map" : "scene");
		const Vector3 target_position = StudioScene3D::get_vec3(p_exit, "target_position");
		if (!id.is_empty() && target_position != Vector3()) {
			has_pending_position_3d = true;
			pending_position_3d = target_position;
		}
	}
	if (id.is_empty()) {
		_show_message(TTR("This door isn't linked yet."));
		return;
	}
	_log(vformat(TTR("Exit %s: %s"), _get_string(p_exit, "name"), id), LOG_WORLD);
	const String video = _get_string(p_exit, "transition_video");
	if (!video.is_empty()) {
		if (_play_transition_video(video, kind, id, door)) {
			return;
		}
		_log(vformat(TTR("Exit %s: can't play %s; fading instead."), _get_string(p_exit, "name"), video), LOG_ERROR);
	}
	_request_area_change(kind, id, door);
}

void StudioPlayPage::_update_actors_3d(double p_delta) {
	const real_t dt = real_t(p_delta);
	const auto step_toward = [&](Vector3 &r_feet, Vector3 &p_target, real_t p_speed, String &r_facing, bool p_grounded) {
		const Vector3 offset = p_target - r_feet;
		if (offset.length() > 0.01) {
			if (free_movement && Math::abs(offset.z) > Math::abs(offset.x)) {
				r_facing = offset.z < 0 ? "up" : "down";
			} else if (Math::abs(offset.x) > 0.01) {
				r_facing = offset.x < 0 ? "left" : "right";
			}
		}
		if (p_grounded) {
			return StudioScene3D::ground_step(walk_solids_3d, floor_height_3d, r_feet, p_target, p_speed, dt);
		}
		r_feet = r_feet.move_toward(p_target, p_speed * dt);
		return r_feet.distance_to(p_target) < 0.01;
	};
	if (player_scripted && step_toward(player_position_3d, player_target_3d, player_speed, facing, player_ground_snap_3d)) {
		player_position_3d = player_target_3d;
		player_scripted = false;
	}
	for (KeyValue<String, Actor> &E : actors) {
		if (E.value.moving && step_toward(E.value.feet_3d, E.value.target_3d, E.value.speed, E.value.facing, E.value.ground_snap)) {
			E.value.feet_3d = E.value.target_3d;
			E.value.moving = false;
		}
	}
}

// The director's shot (with follow and slides), plus the camera shake, onto world_3d.
void StudioPlayPage::_update_camera_3d(double p_delta) {
	if (!world_3d_root) {
		return;
	}
	if (resume_follow && !director.is_sliding()) {
		resume_follow = false;
		director.set_follow(true, resume_follow_target, resume_follow_offset, resume_follow_smoothing);
	}
	const String target = director.get_tracked_target();
	director.update(real_t(p_delta), director.is_tracking() ? _camera_point_3d(target) : Vector3());
	const StudioCameraDirector::Shot &shot = director.get_shot();
	Transform3D view = shot.get_transform();
	if (shake_time > 0) {
		const real_t strength = shake_power * real_t(0.02) * (shake_time / MAX(real_t(0.01), shake_duration));
		const Vector3 jitter(real_t(Math::sin(anim_time * 90.0)), real_t(Math::cos(anim_time * 75.0)), 0);
		view.origin += view.basis.xform(jitter * strength);
	}
	world_3d->set_camera_override(view, shot.fov);
}

// Tells each NPC's outline ("highlight": "hover" / "interact") whether the pointer is on it and whether the
// interact key would reach it.
void StudioPlayPage::_update_sprite_highlights_3d() {
	const Array objects = _get_array(area, "objects");
	int hovered = -1;
	bool looked = false;
	for (const Npc3D &npc : npcs_3d) {
		const Actor *actor = actors.getptr(npc.handle);
		if (!actor || actor->object_id != npc.object_id || !actor->sprite_3d || !actor->sprite_3d->has_node(NodePath("Outline"))) {
			continue;
		}
		if (!looked) {
			looked = true;
			if (_can_point_and_click()) {
				const HoverTarget target = _pick_3d(hud_layer->get_local_mouse_position());
				if (target.kind == HOVER_NPC_3D) {
					hovered = target.index;
				}
			}
		}
		const Vector2 apart(actor->feet_3d.x - player_position_3d.x, actor->feet_3d.z - player_position_3d.z);
		const real_t radius = _get_float(Dictionary(objects[npc.index]), "interact_radius", 1.2);
		StudioSpriteOutline::set_state(actor->sprite_3d, npc.index == hovered, _is_npc_active_3d(npc) && apart.length() <= radius);
	}
}

void StudioPlayPage::_sync_sprites_3d() {
	if (player_node_3d) {
		player_node_3d->set_position(player_position_3d);
		player_node_3d->set_visible(player_visible);
		if (facing == "left" || facing == "right") {
			side_facing_3d = facing;
		}
		_apply_sprite_frame(player_sprite_3d, player_id, facing, moving, player_anim_until > anim_time ? player_animation : String(), rpg_sheet_3d, side_facing_3d, !free_movement && player_rest.update(moving, facing));
		StudioScene3D::place_character_shadow(player_node_3d, walk_solids_3d, floor_height_3d);
	}
	for (KeyValue<String, Actor> &E : actors) {
		Actor &actor = E.value;
		if (!actor.node_3d) {
			continue;
		}
		actor.node_3d->set_position(actor.feet_3d);
		actor.node_3d->set_visible(actor.visible);
		if (actor.facing == "left" || actor.facing == "right") {
			actor.side_facing = actor.facing;
		}
		if (actor.sheet_3d) {
			_apply_sprite_frame(actor.sprite_3d, _visual_id(E.key), actor.facing, actor.moving, actor.anim_until > anim_time ? actor.animation : String(), rpg_sheet_3d, actor.side_facing, !free_movement && actor.rest.update(actor.moving, actor.facing));
		}
		StudioScene3D::place_character_shadow(actor.node_3d, walk_solids_3d, floor_height_3d);
	}
	_sync_balloons_3d();
	_update_sprite_highlights_3d();
	_update_god_ray_boxes_3d();
}

// After Set Light / Ray adds or removes a ray: shorten every ray against the solids again.
void StudioPlayPage::_refresh_god_rays_3d() {
	god_rays_3d.clear();
	if (!world_3d_root) {
		return;
	}
	StudioGodRays::apply_occlusion(world_3d_root, walk_solids_3d, true, floor_height_3d);
	StudioGodRays::collect(world_3d_root, god_rays_3d);
}

// The moving characters, as boxes the rays' shader cuts them behind. Their sprites write depth where
// opaque (see configure_sprite and _apply_walker_3d), so a ray fades against them too.
void StudioPlayPage::_update_god_ray_boxes_3d() {
	if (god_rays_3d.is_empty()) {
		return;
	}
	Vector<AABB> boxes;
	const auto write_depth = [](Sprite3D *p_sprite, bool p_opaque) {
		if (!p_sprite) {
			return;
		}
		// A see-through sprite (opacity below 1) keeps blending.
		const SpriteBase3D::AlphaCutMode cut = p_opaque && p_sprite->get_modulate().a >= 0.999 ? StudioScene3D::configured_alpha_cut(p_sprite) : SpriteBase3D::ALPHA_CUT_DISABLED;
		if (p_sprite->get_alpha_cut_mode() != cut) {
			p_sprite->set_alpha_cut_mode(cut);
		}
	};
	const auto add_box = [&](const Vector3 &p_feet) {
		boxes.push_back(AABB(p_feet - Vector3(0.25, 0, 0.15), Vector3(0.5, BODY_HEIGHT_3D, 0.3)));
	};
	if (player_node_3d && player_visible) {
		add_box(player_position_3d);
		write_depth(player_sprite_3d, true);
	}
	for (const KeyValue<String, Actor> &E : actors) {
		if (E.value.node_3d && E.value.present && E.value.visible) {
			add_box(E.value.feet_3d);
			write_depth(E.value.sprite_3d, true);
		}
	}
	const Array objects = _get_array(area, "objects");
	for (const Walker3D &walker : walkers_3d) {
		if (!walker.sprite || walker.zone < 0 || walker.zone >= objects.size()) {
			continue;
		}
		if (walker.alpha >= 0.5) {
			add_box(StudioScene3D::item_transform(objects[walker.zone]).xform(walker.feet));
		}
	}
	StudioGodRays::set_boxes(god_rays_3d, boxes);
}

// Set 3D Movement Mode: Side (X) or Free (X/Z) from now until the area changes. Switching to Side keeps
// the player's Z; a player facing up or down turns to the last side it faced.
void StudioPlayPage::_set_movement_3d(const String &p_movement) {
	free_movement = p_movement == "free";
	Dictionary settings = area.duplicate();
	settings["movement"] = p_movement;
	rpg_sheet_3d = StudioScene3D::uses_rpg_sheet(settings); // Sprite Sheet Auto follows the movement.
	if (!free_movement && facing != "left" && facing != "right") {
		facing = side_facing_3d;
	}
	click_walk_index = -1;
}

void StudioPlayPage::_apply_sprite_frame(Sprite3D *p_sprite, const String &p_character_id, const String &p_facing, bool p_moving, const String &p_animation, bool p_rpg, const String &p_side_facing, bool p_rested) {
	if (!p_sprite) {
		return;
	}
	Ref<Texture2D> sheet;
	Rect2 region;
	bool mirror = false;
	bool found = _character_frame(p_character_id, p_facing, p_moving, p_animation, p_rpg, sheet, region, mirror, p_side_facing, p_rested);
	if (!found && p_rpg) {
		found = _character_frame(p_character_id, p_facing, p_moving, p_animation, false, sheet, region, mirror, p_side_facing, p_rested); // No top-down sheet.
	}
	if (!found) {
		return; // Keeps its own texture (the object's texture_path, or the stand-in).
	}
	p_sprite->set_texture(sheet);
	p_sprite->set_region_enabled(true);
	p_sprite->set_region_rect(region);
	p_sprite->set_flip_h(mirror);
	p_sprite->set_centered(true);
	StudioScene3D::anchor_sprite(p_sprite, region.size.y); // Feet at the node's origin.
}

Vector3 StudioPlayPage::_camera_point_3d(const String &p_who_key) const {
	const Vector3 at = _who_position_3d(p_who_key);
	// camera_bounds limits following the player; a camera told to focus on someone else still does.
	return p_who_key == "player" ? StudioScene3D::clamp_camera_point(area, at) : at;
}

Vector3 StudioPlayPage::_who_position_3d(const String &p_who_key) const {
	if (p_who_key != "player") {
		const Actor *actor = actors.getptr(p_who_key);
		if (actor) {
			return actor->feet_3d;
		}
	}
	return player_position_3d;
}

// Camera Zoom in 3D: the fov slides to the scene camera's fov divided by the factor. A follow resumes.
void StudioPlayPage::_camera_zoom_3d(real_t p_factor, real_t p_seconds) {
	// Milestone 3 QoL: an optical zoom on the director's fov track, so a follow keeps going.
	director.zoom_to(StudioCameraDirector::scene_camera_shot(area).fov / MAX(p_factor, real_t(0.01)), p_seconds, StudioCameraDirector::EASE_IN_OUT);
	_log(vformat(TTR("Camera zoom x%s"), String::num(p_factor, 2)), LOG_FX);
}

// Camera Reset in 3D (Milestone 3 QoL): the scene camera's rotation and fov, at its Player Spawn offset from
// where the player is now; following the player resumes when the scene's Camera Follows Player is on.
void StudioPlayPage::_camera_reset_3d(real_t p_seconds) {
	StudioCameraDirector::Shot shot = StudioCameraDirector::scene_camera_shot(area);
	shot.position = _camera_point_3d("player") + camera_follow_offset;
	resume_follow = false;
	director.slide(shot, p_seconds, StudioCameraDirector::EASE_IN_OUT);
	if (camera_follows_player) {
		director.follow_after_move("player", FOLLOW_SMOOTHING_3D);
	}
	_log(TTR("Camera reset"), LOG_FX);
}

void StudioPlayPage::_camera_focus_3d(const String &p_who_key) {
	resume_follow = false;
	director.set_follow(true, p_who_key, director.get_shot().position - _camera_point_3d(p_who_key), FOLLOW_SMOOTHING_3D);
	_log(vformat(TTR("Camera focus: %s"), p_who_key), LOG_FX);
}

bool StudioPlayPage::_exec_command_3d(const Dictionary &p_command, const String &p_cmd, real_t p_frames_time) {
	if (p_cmd == "camera_move") {
		String error;
		const StudioCameraDirector::Shot shot = StudioCameraDirector::resolve_move(area, p_command, director.get_shot(), error);
		if (!error.is_empty()) {
			_log(error, LOG_ERROR);
		}
		resume_follow = false; // A Camera Move ends following until Camera Reset or Camera Follow.
		const real_t duration = MAX(real_t(0), real_t(_get_float(p_command, "duration", 1.0)));
		const bool slide = _get_string(p_command, "mode") == "smooth_slide" && duration > 0;
		if (slide) {
			director.slide(shot, duration, StudioCameraDirector::ease_from_string(_get_string(p_command, "ease")));
			if (_get_bool(p_command, "wait_for_completion", true)) {
				event_wait = WAIT_CAMERA;
			}
		} else {
			director.cut(shot);
		}
		if (_get_bool(p_command, "follow_player", false)) {
			director.follow_after_move("player", FOLLOW_SMOOTHING_3D); // Keeps this framing as the player walks.
		}
		const String marker_id = _get_string(p_command, "marker_id");
		_log(vformat(TTR("Camera %s to %s"), slide ? TTR("slide") : TTR("cut"), marker_id.is_empty() ? TTR("a position") : marker_id), LOG_FX);
		return true;
	}
	if (p_cmd == "camera_follow") {
		const bool enabled = _get_bool(p_command, "enabled", true);
		const String target_text = _get_string(p_command, "target_id");
		const String who = _who_key(target_text.is_empty() ? String("player") : target_text);
		if (enabled && who.is_empty()) {
			_log(vformat(TTR("Camera Follow: %s isn't in %s."), target_text, area_id), LOG_ERROR);
			return true;
		}
		resume_follow = false;
		director.set_follow(enabled, who, StudioScene3D::get_vec3(p_command, "offset", Vector3(0, 1.8, 7)), real_t(_get_float(p_command, "smoothing", 4.0)));
		_log(enabled ? vformat(TTR("Camera follows %s"), who) : TTR("Camera follow off"), LOG_FX);
		return true;
	}
	if (p_cmd == "camera_reset") {
		_camera_reset_3d(p_frames_time);
		return true;
	}
	if (p_cmd == "camera_zoom_3d") {
		// Milestone 3 QoL: an optical zoom (fov only); fov > 0 sets it, else the scene camera's fov / zoom_factor.
		const real_t fov_value = real_t(_get_float(p_command, "fov", 0.0));
		const real_t factor = MAX(real_t(_get_float(p_command, "zoom_factor", 2.0)), real_t(0.01));
		const real_t target_fov = fov_value > 0 ? fov_value : StudioCameraDirector::scene_camera_shot(area).fov / factor;
		const real_t duration = MAX(real_t(_get_float(p_command, "duration", 0.5)), real_t(0));
		director.zoom_to(target_fov, duration, StudioCameraDirector::ease_from_string(_get_string(p_command, "ease")));
		if (duration > 0 && _get_bool(p_command, "wait_for_completion", true)) {
			event_wait = WAIT_CAMERA;
		}
		_log(vformat(TTR("Camera zoom to fov %s"), String::num(target_fov, 1)), LOG_FX);
		return true;
	}
	if (p_cmd == "camera_zoom") {
		_camera_zoom_3d(CLAMP(real_t(_get_float(p_command, "factor", 1.0)), real_t(0.25), real_t(4.0)), p_frames_time);
		return true;
	}
	if (p_cmd == "camera_focus") {
		const String who = _who_key(_get_string(p_command, "who"));
		if (who.is_empty()) {
			_log(vformat(TTR("Camera focus: %s isn't in %s."), _get_string(p_command, "who"), area_id), LOG_ERROR);
		} else {
			_camera_focus_3d(who);
		}
		return true;
	}
	if (p_cmd == "move" || p_cmd == "set_position") {
		const String who = _who_key(_get_string(p_command, "who"));
		if (who.is_empty()) {
			_log(vformat(TTR("%s: %s isn't in %s."), p_cmd, _get_string(p_command, "who"), area_id), LOG_ERROR);
			return true;
		}
		if (!p_command.has("position")) {
			_log(vformat(TTR("%s has no 3D Position; skipped in the 3D area %s."), p_cmd, area_id), LOG_ERROR);
			return true;
		}
		const Vector3 point = StudioScene3D::get_vec3(p_command, "position");
		if (p_cmd == "set_position") {
			String new_facing = _get_string(p_command, "facing");
			if (!free_movement && new_facing != "left" && new_facing != "right") {
				new_facing = String(); // Side movement only faces left or right; keep the current facing.
			}
			if (who == "player") {
				player_position_3d = point;
				player_target_3d = point;
				player_scripted = false;
				player_falling_3d = false; // Placed by an event: the height is kept until the player walks.
				fall_speed_3d = 0;
				facing = new_facing.is_empty() ? facing : new_facing;
				if (!new_facing.is_empty()) {
					player_rest.clear();
				}
			} else {
				Actor &actor = actors[who];
				actor.feet_3d = point;
				actor.target_3d = point;
				actor.moving = false;
				actor.facing = new_facing.is_empty() ? actor.facing : new_facing;
				if (!new_facing.is_empty()) {
					actor.rest.clear();
				}
			}
			return true;
		}
		const int speed_index = CLAMP(_get_int(p_command, "speed", 3), 1, 6) - 1;
		const real_t speed = walk_speed_3d * MOVE_SPEEDS[speed_index] * _speed_multiplier(who);
		if (who == "player") {
			player_target_3d = point;
			player_speed = speed;
			player_scripted = true;
			player_falling_3d = false;
			fall_speed_3d = 0;
		} else {
			Actor &actor = actors[who];
			actor.target_3d = point;
			actor.speed = speed;
			actor.moving = true;
		}
		if (_get_bool(p_command, "wait", true)) {
			event_wait_who = who;
			event_wait = WAIT_MOVE;
		}
		return true;
	}
	if (p_cmd == "set_light") {
		_set_light_3d(p_command, p_frames_time);
		return true;
	}
	if (p_cmd == "transform_prop") {
		_transform_prop_3d(p_command);
		return true;
	}
	if (p_cmd == "set_movement_3d") {
		String movement = _get_string(p_command, "movement");
		if (movement != "side" && movement != "free") {
			_log(vformat(TTR("Set 3D Movement Mode: \"%s\" isn't side or free; using side."), movement), LOG_ERROR);
			movement = "side";
		}
		movement_override_3d = movement;
		_set_movement_3d(movement);
		_log(vformat(TTR("3D movement: %s"), free_movement ? TTR("Free (X/Z)") : TTR("Side (X)")), LOG_WORLD);
		return true;
	}
	if (p_cmd == "weather_3d") {
		const String preset = _get_string(p_command, "preset");
		if (!preset.is_empty() && !StudioWeather3D::is_preset(preset)) {
			_log(vformat(TTR("Set Weather: unknown preset \"%s\"; clearing the weather."), preset), LOG_ERROR);
		}
		const StudioWeather3D::State state = StudioWeather3D::state_from_dict(p_command);
		weather_fx.set_weather(state, MAX(real_t(_get_float(p_command, "transition", 1.0)), real_t(0)));
		weather_fx.update(0, _weather_focus_3d());
		_log(state.is_active() ? vformat(TTR("Weather: %s (intensity %s)"), state.preset, String::num(state.intensity, 2)) : String(TTR("Weather cleared")), LOG_FX);
		return true;
	}
	if (p_cmd == "ambience") {
		bool has_zone = false;
		const Array objects = _get_array(area, "objects");
		for (int i = 0; i < objects.size(); i++) {
			has_zone = has_zone || _get_string(objects[i], "kind") == "crowd_zone_3d";
		}
		if (!has_zone) {
			_log(vformat(TTR("Set Ambience Crowd: the 3D area %s needs a Crowd Zone."), area_id), LOG_ERROR);
		}
		return false; // The overrides are set like in 2D; the zones read them.
	}
	return false;
}

// ---------------------------------------------------------------------------
// Phase 2: the 3D player's node, NPC variants, lights, hover and click, and crowd zones.

// The player: an animated Sprite3D from the character's sheet. Without a sheet, the Player Spawn's own
// sprite walks instead. Called again by Swap Character Sprite.
void StudioPlayPage::_build_player_3d() {
	if (!world_3d_root) {
		return;
	}
	if (player_node_3d && player_node_3d != spawn_node_3d) {
		world_3d_root->remove_child(player_node_3d);
		player_node_3d->queue_free();
	}
	player_node_3d = nullptr;
	player_sprite_3d = nullptr;
	Ref<Texture2D> probe_sheet;
	Rect2 probe_region;
	bool probe_mirror = false;
	const bool has_sheet = _character_frame(player_id, facing, false, String(), rpg_sheet_3d, probe_sheet, probe_region, probe_mirror) || _character_frame(player_id, facing, false, String(), false, probe_sheet, probe_region, probe_mirror);
	if (!has_sheet && spawn_node_3d) {
		spawn_node_3d->set_visible(true);
		player_node_3d = spawn_node_3d;
		player_sprite_3d = Object::cast_to<Sprite3D>(spawn_node_3d->get_node_or_null(NodePath("Sprite")));
		return;
	}
	if (spawn_node_3d) {
		spawn_node_3d->set_visible(false); // The real player stands here instead.
	}
	player_node_3d = memnew(Node3D);
	player_node_3d->set_name("Player");
	if (spawn_node_3d) {
		player_node_3d->set_scale(spawn_node_3d->get_scale()); // The Player Spawn's Scale sizes the walking player too.
	}
	player_sprite_3d = memnew(Sprite3D);
	player_sprite_3d->set_name("Sprite");
	player_sprite_3d->set_pixel_size(player_pixel_size);
	player_sprite_3d->set_billboard_mode(StandardMaterial3D::BILLBOARD_FIXED_Y);
	Dictionary spawn_object;
	for (const Variant &entry : _get_array(area, "objects")) {
		if (entry.get_type() == Variant::DICTIONARY && _get_string(Dictionary(entry), "kind") == "player_spawn") {
			spawn_object = entry;
			break;
		}
	}
	Dictionary who;
	who["character_id"] = player_id;
	StudioScene3D::configure_sprite(player_sprite_3d, bool(spawn_object.get("filter_nearest", true)), StudioScene3D::sprite_settings(spawn_object, StudioScene3D::character_record(who)));
	player_node_3d->add_child(player_sprite_3d);
	if (StudioScene3D::has_character_shadows(area)) {
		player_node_3d->add_child(StudioScene3D::make_character_shadow());
	}
	// The Player Spawn's opacity carries to the walking player.
	if (const Sprite3D *marker = spawn_node_3d ? Object::cast_to<Sprite3D>(spawn_node_3d->get_node_or_null(NodePath("Sprite"))) : nullptr) {
		const real_t opacity = marker->get_modulate().a;
		StudioPropBuilder::apply_opacity(player_node_3d, opacity);
		if (GeometryInstance3D *shadow = Object::cast_to<GeometryInstance3D>(player_node_3d->get_node_or_null(NodePath("Shadow")))) {
			shadow->set_transparency(1.0 - opacity);
		}
	}
	world_3d_root->add_child(player_node_3d);
}

// Several npc objects may share a character: its actor is the first whose Switch condition passes. The
// others are hidden, don't block and can't be used. A newly bound object starts where it was placed.
void StudioPlayPage::_refresh_npc_bindings_3d() {
	if (mode != MODE_SCENE_3D || !world_3d_root) {
		return;
	}
	const Array objects = _get_array(area, "objects");
	HashMap<String, int> chosen; // Handle -> index into npcs_3d.
	for (int i = 0; i < npcs_3d.size(); i++) {
		if (!chosen.has(npcs_3d[i].handle) && _condition_met(objects[npcs_3d[i].index])) {
			chosen.insert(npcs_3d[i].handle, i);
		}
	}
	for (int i = 0; i < npcs_3d.size(); i++) {
		const int *pick = chosen.getptr(npcs_3d[i].handle);
		Node3D *node = StudioScene3D::find_object_node(world_3d_root, npcs_3d[i].object_id);
		if (node && (!pick || *pick != i)) {
			node->set_visible(false);
		}
	}
	for (KeyValue<String, Actor> &E : actors) {
		Actor &actor = E.value;
		const int *pick = chosen.getptr(E.key);
		if (!pick) {
			actor.present = false;
			actor.object_id = String();
			actor.node_3d = nullptr;
			actor.sprite_3d = nullptr;
			actor.moving = false;
			continue;
		}
		const Npc3D &npc = npcs_3d[*pick];
		actor.present = true;
		if (actor.object_id == npc.object_id) {
			continue; // The same object stays where it is.
		}
		const Dictionary object = objects[npc.index];
		actor.object_id = npc.object_id;
		actor.feet_3d = StudioScene3D::get_vec3(object, "position");
		actor.ground_snap = StudioScene3D::ground_snap_enabled(area, object);
		if (actor.ground_snap) {
			actor.feet_3d = StudioScene3D::ground_walk(walk_solids_3d, actor.feet_3d, actor.feet_3d, floor_height_3d);
		}
		actor.target_3d = actor.feet_3d;
		actor.moving = false;
		actor.facing = StudioScene3D::sheet_facing(object, rpg_sheet_3d);
		actor.rest.clear();
		actor.passable = _get_bool(object, "passable", true);
		actor.node_3d = StudioScene3D::find_object_node(world_3d_root, npc.object_id);
		actor.sprite_3d = actor.node_3d ? Object::cast_to<Sprite3D>(actor.node_3d->get_node_or_null(NodePath("Sprite"))) : nullptr;
		const CharacterVisual *visual = characters.getptr(_visual_id(E.key));
		actor.sheet_3d = (_get_string(object, "texture_path").is_empty() || !actor.visual_id.is_empty()) && visual && (visual->sprite.is_valid() || visual->rpg.is_valid());
	}
}

bool StudioPlayPage::_is_npc_active_3d(const Npc3D &p_npc) const {
	const Actor *actor = actors.getptr(p_npc.handle);
	return actor && actor->present && actor->visible && actor->object_id == p_npc.object_id;
}

// Set Light on the 3D lights with this ID, until the area changes. Intensity is the light's energy
// (-1 keeps it).
void StudioPlayPage::_set_light_3d(const Dictionary &p_command, real_t p_seconds) {
	const String target = _get_string(p_command, "target");
	Vector<Light3D *> found;
	if (world_3d_root && !target.is_empty()) {
		for (int i = 0; i < world_3d_root->get_child_count(); i++) {
			Light3D *light = Object::cast_to<Light3D>(world_3d_root->get_child(i));
			if (light && String(light->get_meta(SNAME("studio_light_id"), String())) == target) {
				found.push_back(light);
			}
		}
	}
	if (found.is_empty()) {
		_log(vformat(TTR("Set Light / Ray: no light \"%s\" in %s."), target, area_id), LOG_ERROR);
		return;
	}
	const bool enabled = _get_bool(p_command, "enabled", true);
	const bool change_color = _get_bool(p_command, "change_color", false);
	const String color_text = _get_string(p_command, "color");
	const real_t intensity = _get_float(p_command, "intensity", -1);
	const bool change_ray = _get_bool(p_command, "change_ray", false);
	const bool god_ray = _get_bool(p_command, "god_ray", true);
	const real_t ray_opacity = _get_float(p_command, "ray_opacity", -1); // -1 keeps the light's own.
	for (Light3D *light : found) {
		light->set_visible(enabled);
		if (change_ray) {
			if (ray_opacity >= 0) {
				light->set_meta(SNAME("studio_ray_opacity"), MIN(ray_opacity, real_t(1)));
			}
			StudioGodRays::set_ray(light, god_ray, light->get_meta(SNAME("studio_ray_opacity"), 0.25)); // Directional lights are ignored.
		}
		LightBlend3D blend;
		blend.light = light;
		blend.from = light->get_color();
		blend.to = change_color && Color::html_is_valid(color_text) ? Color::html(color_text) : blend.from;
		blend.from_energy = light->get_param(Light3D::PARAM_ENERGY);
		blend.to_energy = intensity >= 0 ? CLAMP(intensity, real_t(0), real_t(16)) : blend.from_energy;
		blend.duration = p_seconds;
		for (int b = light_blends_3d.size() - 1; b >= 0; b--) {
			if (light_blends_3d[b].light == light) {
				light_blends_3d.remove_at(b);
			}
		}
		light_blends_3d.push_back(blend); // A duration of 0 applies right below.
	}
	if (change_ray) {
		_refresh_god_rays_3d();
	}
	_update_lights_3d(0);
	_log(vformat(TTR("Light %s: %s"), target, enabled ? "ON" : "OFF"), LOG_FX);
}

void StudioPlayPage::_update_lights_3d(double p_delta) {
	for (int b = light_blends_3d.size() - 1; b >= 0; b--) {
		LightBlend3D &blend = light_blends_3d.write[b];
		blend.time += real_t(p_delta);
		const real_t t = blend.duration > 0 ? MIN(real_t(1), blend.time / blend.duration) : real_t(1);
		const Color color = blend.from.lerp(blend.to, t);
		blend.light->set_color(color);
		blend.light->set_param(Light3D::PARAM_ENERGY, Math::lerp(blend.from_energy, blend.to_energy, t));
		StudioScene3D::set_god_ray_color(blend.light, color);
		if (t >= 1) {
			light_blends_3d.remove_at(b);
		}
	}
}

// ---------------------------------------------------------------------------
// Transform Prop (StudioPropMotion): moves this area's copy of the object, so hover, interaction and walk
// solids follow it. Collision is rebuilt when a motion ends.

void StudioPlayPage::_place_prop_3d(const Dictionary &p_object) {
	Node3D *node = StudioScene3D::editable_object_node(world_3d_root, p_object); // Out of its tile batch, if in one.
	StudioScene3D::place_object_node(node, p_object);
}

void StudioPlayPage::_update_moving_solids_3d() {
	if (!moving_props_3d || !world_3d_root) {
		return;
	}
	walk_solids_3d.resize(walk_static_count_3d);
	StudioScene3D::append_moving_walk_solids(world_3d_root, walk_solids_3d);
}

void StudioPlayPage::_refresh_walk_solids_3d() {
	walk_solids_3d.clear();
	const Array objects = _get_array(area, "objects");
	for (int i = 0; i < objects.size(); i++) {
		if (objects[i].get_type() == Variant::DICTIONARY) {
			StudioScene3D::append_walk_solids(objects[i], walk_solids_3d);
		}
	}
	walk_static_count_3d = walk_solids_3d.size();
	_update_moving_solids_3d();
	_refresh_god_rays_3d(); // Rays are shortened against the solids.
}

void StudioPlayPage::_transform_prop_3d(const Dictionary &p_command) {
	const String target = _get_string(p_command, "target");
	Dictionary object = StudioPropMotion::find_object(_get_array(area, "objects"), target);
	if (object.is_empty() || !StudioPropMotion::is_movable_kind(_get_string(object, "kind"))) {
		_log(vformat(TTR("Transform Prop: no prop, tile or sprite \"%s\" in %s."), target, area_id), LOG_ERROR);
		return;
	}
	StudioPropMotion::Motion motion = StudioPropMotion::start(object, p_command);
	_log(vformat(TTR("Transform Prop: %s"), StudioPropMotion::describe(p_command)), LOG_WORLD);
	if (motion.duration <= 0) {
		StudioPropMotion::finish(motion, object);
		prop_motions_3d.erase(target);
		_place_prop_3d(object);
		_refresh_walk_solids_3d();
		return;
	}
	prop_motions_3d[target] = motion; // A newer motion replaces one still running, from where it got to.
	if (_get_bool(p_command, "wait", true)) {
		event_wait = WAIT_PROP;
		event_wait_who = target;
	}
}

void StudioPlayPage::_update_prop_motions_3d(double p_delta) {
	if (prop_motions_3d.is_empty()) {
		return;
	}
	const Array objects = _get_array(area, "objects");
	Vector<String> ended;
	for (KeyValue<String, StudioPropMotion::Motion> &entry : prop_motions_3d) {
		Dictionary object = StudioPropMotion::find_object(objects, entry.key);
		if (object.is_empty()) {
			ended.push_back(entry.key);
			continue;
		}
		if (StudioPropMotion::step(entry.value, real_t(p_delta), object)) {
			ended.push_back(entry.key);
		}
		_place_prop_3d(object);
	}
	if (!ended.is_empty()) {
		for (const String &id : ended) {
			prop_motions_3d.erase(id);
		}
		_refresh_walk_solids_3d();
	}
}

// A nameplate: Display Name; else an NPC's character name, or "To <area>" for a linked exit; else the
// object's name or ID.
String StudioPlayPage::_target_name_3d(const Dictionary &p_object) const {
	const bool is_npc = _get_string(p_object, "kind") == "npc";
	const bool is_exit = !is_npc && _get_string(p_object, "trigger_type") == "exit";
	String name = _get_string(p_object, "display_name");
	if (name.is_empty() && is_npc) {
		const String *handle = object_character_3d.getptr(_get_string(p_object, "id"));
		const CharacterVisual *visual = handle ? characters.getptr(_visual_id(*handle)) : nullptr;
		name = visual ? _get_string(visual->record, "display_name") : String();
	}
	if (name.is_empty() && is_exit) {
		const String title = door_titles.get(_get_string(p_object, "target_door"), String());
		name = title.is_empty() ? String() : vformat(TTR("To %s"), title);
	}
	if (name.is_empty()) {
		name = _get_string(p_object, "name");
	}
	if (name.is_empty()) {
		name = _get_string(p_object, "id");
	}
	if (is_exit && _get_bool(p_object, "locked", false)) {
		name += TTR(" (locked)");
	}
	return name;
}

// The nearest NPC sprite or action-key trigger box under the mouse. Props don't hide them.
StudioPlayPage::HoverTarget StudioPlayPage::_pick_3d(const Vector2 &p_canvas_point) const {
	HoverTarget best;
	const Size2 canvas_size = canvas->get_size();
	if (!world_3d_root || canvas_size.x <= 0 || canvas_size.y <= 0) {
		return best;
	}
	const Vector2 point = p_canvas_point * (world_3d->get_size() / canvas_size);
	const Vector3 origin = world_3d->get_ray_origin(point);
	const Vector3 direction = world_3d->get_ray_direction(point);
	Vector3 right = world_3d->get_camera_transform().basis.get_column(0);
	right.y = 0;
	right = right.length_squared() > 0 ? right.normalized() : Vector3(1, 0, 0);
	const Vector3 normal = right.cross(Vector3(0, 1, 0));
	real_t nearest = Math::INF;
	const Array objects = _get_array(area, "objects");
	const auto take = [&](int p_kind, int p_index, real_t p_distance, bool p_reach) {
		if (p_distance >= nearest) {
			return;
		}
		nearest = p_distance;
		best.kind = p_kind;
		best.index = p_index;
		best.name = _target_name_3d(objects[p_index]);
		best.reach = p_reach;
	};
	for (const Npc3D &npc : npcs_3d) {
		if (!_is_npc_active_3d(npc)) {
			continue;
		}
		const Actor *actor = actors.getptr(npc.handle);
		Size2 size(0.8, 1.7);
		const Sprite3D *sprite = actor->sprite_3d;
		if (sprite && sprite->get_texture().is_valid()) {
			const Size2 pixels = sprite->is_region_enabled() ? sprite->get_region_rect().size : sprite->get_texture()->get_size();
			const Vector3 scale = actor->node_3d->get_scale().abs();
			size = Size2(pixels.x * scale.x, pixels.y * scale.y) * sprite->get_pixel_size();
		}
		const real_t facing_dot = direction.dot(normal);
		if (Math::abs(facing_dot) < 0.00001) {
			continue;
		}
		const Vector3 center = actor->feet_3d + Vector3(0, size.y * 0.5, 0);
		const real_t distance = (center - origin).dot(normal) / facing_dot;
		const Vector3 offset = origin + direction * distance - center;
		if (distance <= 0 || Math::abs(offset.dot(right)) > size.x * 0.5 || Math::abs(offset.y) > size.y * 0.5) {
			continue;
		}
		const Vector2 apart(actor->feet_3d.x - player_position_3d.x, actor->feet_3d.z - player_position_3d.z);
		take(HOVER_NPC_3D, npc.index, distance, apart.length() <= real_t(_get_float(objects[npc.index], "interact_radius", 1.2)));
	}
	for (int i = 0; i < objects.size(); i++) {
		const Dictionary trigger = objects[i];
		const String type = _get_string(trigger, "trigger_type");
		if (_get_string(trigger, "kind") != "trigger_3d" || _get_string(trigger, "activation") != "action" || (type != "event" && type != "exit") || !_condition_met(trigger)) {
			continue;
		}
		const Transform3D xform = _trigger_transform_3d(trigger);
		const Transform3D inverse = xform.affine_inverse();
		const Vector3 box_size = StudioScene3D::get_vec3(trigger, "size", Vector3(1, 2, 1)).maxf(0.05);
		const AABB box(-box_size * 0.5, box_size);
		Vector3 hit;
		bool inside = false;
		if (box.find_intersects_ray(inverse.xform(origin), inverse.basis.xform(direction), inside, &hit)) {
			take(HOVER_TRIGGER_3D, i, origin.distance_to(xform.xform(hit)), _in_trigger_3d(trigger, player_position_3d));
		}
	}
	return best;
}

// In reach: use it now. Else walk straight there and use it on arrival.
void StudioPlayPage::_click_interact_3d(const Vector2 &p_canvas_point) {
	click_walk_index = -1;
	if (!_can_point_and_click() || interact_block_time > 0) {
		return;
	}
	const HoverTarget target = _pick_3d(p_canvas_point);
	if (target.kind < 0) {
		return;
	}
	if (target.reach) {
		_use_target_3d(target.index, target.name, p_canvas_point);
		return;
	}
	click_walk_index = target.index;
	click_walk_name = target.name;
	click_walk_point = p_canvas_point;
	click_walk_best = Math::INF;
	click_walk_stall = 0;
}

void StudioPlayPage::_use_target_3d(int p_index, const String &p_name, const Vector2 &p_hint_point) {
	const Array objects = _get_array(area, "objects");
	if (p_index < 0 || p_index >= objects.size()) {
		return;
	}
	const Dictionary object = objects[p_index];
	if (_get_string(object, "kind") != "npc") {
		if (_get_string(object, "trigger_type") == "exit") {
			_take_exit_3d(object);
		} else {
			_fire_trigger(object, false);
		}
		return;
	}
	if (!_get_string(object, "event_id").is_empty()) {
		_fire_trigger(object, false);
		return;
	}
	// An NPC without an event runs an action trigger it stands in.
	const Vector3 feet = _attached_position_3d(_get_string(object, "id"));
	for (int i = 0; i < objects.size(); i++) {
		const Dictionary trigger = objects[i];
		if (_get_string(trigger, "kind") != "trigger_3d" || _get_string(trigger, "activation") != "action" || !_condition_met(trigger) || !_in_trigger_3d(trigger, feet)) {
			continue;
		}
		if (_get_string(trigger, "trigger_type") == "exit") {
			_take_exit_3d(trigger);
			return;
		}
		if (_get_string(trigger, "trigger_type") == "event") {
			_fire_trigger(trigger, false);
			return;
		}
	}
	reach_hint_text = vformat(TTR("%s has nothing to say right now."), p_name);
	reach_hint_point = p_hint_point;
	reach_hint_time = 1.6;
}

void StudioPlayPage::_update_click_walk_3d(double p_delta) {
	const Array objects = _get_array(area, "objects");
	const int index = click_walk_index;
	if (index < 0 || index >= objects.size()) {
		click_walk_index = -1;
		return;
	}
	const Dictionary object = objects[index];
	const bool is_npc = _get_string(object, "kind") == "npc";
	Vector3 destination;
	if (is_npc) {
		const String *handle = object_character_3d.getptr(_get_string(object, "id"));
		const Actor *actor = handle ? actors.getptr(*handle) : nullptr;
		if (!actor || !actor->present || !actor->visible || actor->object_id != _get_string(object, "id")) {
			click_walk_index = -1;
			return;
		}
		destination = actor->feet_3d;
	} else {
		if (!_condition_met(object)) {
			click_walk_index = -1;
			return;
		}
		destination = _trigger_transform_3d(object).origin;
	}
	const auto in_reach = [&]() {
		if (!is_npc) {
			return _in_trigger_3d(object, player_position_3d);
		}
		return Vector2(destination.x - player_position_3d.x, destination.z - player_position_3d.z).length() <= real_t(_get_float(object, "interact_radius", 1.2));
	};
	const auto offset_left = [&]() {
		Vector3 offset = destination - player_position_3d;
		offset.y = 0;
		if (!free_movement) {
			offset.z = 0; // Side movement only walks along X.
		}
		return offset;
	};
	const auto arrive = [&]() {
		click_walk_index = -1;
		moving = false;
		_use_target_3d(index, click_walk_name, click_walk_point);
	};
	const auto give_up = [&]() {
		click_walk_index = -1;
		moving = false;
		reach_hint_text = vformat(TTR("%s is out of reach. Walk closer."), click_walk_name);
		reach_hint_point = click_walk_point;
		reach_hint_time = 1.6;
	};
	if (in_reach()) {
		arrive();
		return;
	}
	const Vector3 offset = offset_left();
	const real_t distance = offset.length();
	if (distance < 0.02) {
		give_up();
		return;
	}
	if (free_movement) {
		const Basis basis = director.get_shot().get_transform().basis;
		const real_t across = offset.dot(basis.get_column(0));
		const real_t away = offset.dot(-basis.get_column(2));
		facing = Math::abs(across) > Math::abs(away) ? (across < 0 ? "left" : "right") : (away > 0 ? "up" : "down");
	} else {
		facing = offset.x < 0 ? "left" : "right";
	}
	_try_step_3d(offset / distance * MIN(distance, walk_speed_3d * _speed_multiplier("player") * real_t(p_delta)));
	if (in_reach()) {
		arrive();
		return;
	}
	const real_t left = offset_left().length();
	if (left < click_walk_best - real_t(0.001)) {
		click_walk_best = left;
		click_walk_stall = 0;
	} else {
		click_walk_stall += real_t(p_delta);
		if (click_walk_stall > 0.4) {
			give_up(); // Something is in the way: there's no path finding.
		}
	}
}

// Each crowd zone keeps up to `density` passersby from its pool inside its box. Set Ambience Crowd
// overrides every zone until the area changes.
void StudioPlayPage::_update_crowd_3d(double p_delta) {
	if (!world_3d_root) {
		return;
	}
	const real_t dt = real_t(p_delta);
	const Array objects = _get_array(area, "objects");
	PackedStringArray present; // Characters standing in the area as NPCs: no walker doubles them.
	for (const Npc3D &npc : npcs_3d) {
		if (_is_npc_active_3d(npc)) {
			present.push_back(_visual_id(npc.handle));
		}
	}
	for (int i = 0; i < objects.size(); i++) {
		const Dictionary object = objects[i];
		if (_get_string(object, "kind") != "crowd_zone_3d") {
			continue;
		}
		const String pool = ambience_pool_override.is_empty() ? _get_string(object, "pool") : ambience_pool_override;
		int density = ambience_density_override >= 0 ? ambience_density_override : _get_int(object, "density", 6);
		density = ambience_visible && !pool.is_empty() ? CLAMP(density, 0, 20) : 0;
		int walking = 0;
		for (int w = 0; w < walkers_3d.size(); w++) {
			Walker3D &walker = walkers_3d.write[w];
			if (walker.zone != i || walker.leaving) {
				continue;
			}
			if (walker.pool != pool || walking >= density || (!walker.character_id.is_empty() && present.has(walker.character_id))) {
				walker.leaving = true;
			} else {
				walking++;
			}
		}
		real_t wait = crowd_timers.has(i) ? crowd_timers[i] - dt : real_t(0);
		while (walking < density && (crowd_fill_now || wait <= 0)) {
			Walker3D walker;
			if (!_make_walker_3d(walker, i, object, pool, crowd_fill_now, present)) {
				wait = 2;
				break;
			}
			walkers_3d.push_back(walker);
			walking++;
			if (!crowd_fill_now) {
				wait = real_t(Math::random(0.4, 1.6));
				break;
			}
		}
		crowd_timers[i] = wait;
	}
	crowd_fill_now = false;

	for (int w = walkers_3d.size() - 1; w >= 0; w--) {
		Walker3D &walker = walkers_3d.write[w];
		bool walking = false;
		if (walker.leaving) {
			walker.alpha -= dt * 2;
		} else {
			walker.alpha = MIN(real_t(1), walker.alpha + dt * 2);
		}
		if (walker.pause > 0) {
			walker.pause -= dt;
		} else if (!walker.path.is_empty()) {
			const Vector3 next = walker.path[0];
			const Vector3 offset = next - walker.feet;
			if (walker.rpg && free_movement && Math::abs(offset.z) > Math::abs(offset.x)) {
				walker.facing = offset.z < 0 ? "up" : "down";
			} else if (Math::abs(offset.x) > 0.01) {
				walker.facing = offset.x < 0 ? "left" : "right";
			}
			walker.feet = walker.feet.move_toward(next, walker.speed * dt);
			walking = true;
			if (walker.feet.distance_to(next) < 0.01) {
				walker.path.remove_at(0);
				walker.pause = walker.pause_after;
				walker.pause_after = 0;
			}
			if (walker.path.size() == 1 && walker.feet.distance_to(walker.path[0]) < walker.speed * real_t(0.5)) {
				walker.leaving = true; // Fades out as it reaches the far side.
			}
		} else {
			walker.leaving = true;
		}
		if (walker.alpha <= 0 || walker.zone >= objects.size()) {
			world_3d_root->remove_child(walker.sprite);
			walker.sprite->queue_free();
			if (walker.shadow) {
				world_3d_root->remove_child(walker.shadow);
				walker.shadow->queue_free();
			}
			walkers_3d.remove_at(w);
			continue;
		}
		_apply_walker_3d(walker, StudioScene3D::item_transform(objects[walker.zone]), walking);
	}
}

// A walker crosses the zone along X (and between depths in free movement). p_in_place starts it anywhere on
// the way; otherwise it fades in at one end.
bool StudioPlayPage::_make_walker_3d(Walker3D &r_walker, int p_zone, const Dictionary &p_object, const String &p_pool, bool p_in_place, const PackedStringArray &p_present) {
	Vector<Dictionary> eligible;
	for (int i = 0; i < crowd_presets.size(); i++) {
		const Dictionary preset = crowd_presets[i];
		const String character_id = _get_string(preset, "character_id");
		if (_get_string(preset, "pool") == p_pool && (character_id.is_empty() || !p_present.has(character_id)) && (!_get_string(preset, "story_sheet").is_empty() || !_get_string(preset, "rpg_sheet").is_empty())) {
			eligible.push_back(preset);
		}
	}
	if (eligible.is_empty()) {
		return false;
	}
	const Dictionary preset = eligible[int(Math::rand() % uint32_t(eligible.size()))];
	r_walker.rpg = rpg_sheet_3d ? !_get_string(preset, "rpg_sheet").is_empty() : _get_string(preset, "story_sheet").is_empty();
	const String path = _get_string(preset, r_walker.rpg ? "rpg_sheet" : "story_sheet");
	if (!crowd_sheets.has(path)) {
		crowd_sheets[path] = StudioNpc::load_sheet(path);
	}
	r_walker.sheet = crowd_sheets[path];
	if (r_walker.sheet.is_null()) {
		return false;
	}
	r_walker.record = preset.duplicate();
	r_walker.record["columns"] = preset.get("story_columns", 1);
	r_walker.record["rows"] = preset.get("story_rows", 1);
	r_walker.record["animations"] = preset.get("story_animations", Array());
	r_walker.zone = p_zone;
	r_walker.pool = p_pool;
	r_walker.character_id = _get_string(preset, "character_id");
	const Vector<Color> tints = StudioNpc::get_tints(preset);
	r_walker.tint = tints.is_empty() ? Color(1, 1, 1) : tints[int(Math::rand() % uint32_t(tints.size()))];
	r_walker.phase = Math::randf() * real_t(10);
	r_walker.speed = real_t(Math::random(0.8, 1.6));
	r_walker.opacity = StudioPropBuilder::read_opacity(p_object);

	const Vector3 half = StudioScene3D::get_vec3(p_object, "size", Vector3(6, 2, 3)).maxf(0.05) * 0.5;
	const real_t side = Math::randf() < 0.5 ? real_t(-1) : real_t(1);
	const real_t lane = real_t(Math::random(double(-half.z), double(half.z)));
	const auto depth = [&]() { return free_movement ? real_t(Math::random(double(-half.z), double(half.z))) : lane; };
	const Vector3 start(side * half.x, -half.y, lane);
	const Vector3 end(-side * half.x, -half.y, depth());
	String behavior = ambience_behavior_override.is_empty() ? _get_string(p_object, "behavior") : ambience_behavior_override;
	if (behavior == "mixed") {
		behavior = Math::randf() < 0.5 ? "pass_through" : "stroll_pause";
	}
	r_walker.feet = start;
	if (behavior == "stroll_pause") {
		const Vector3 stop(real_t(Math::random(double(-half.x * 0.7), double(half.x * 0.7))), -half.y, depth());
		r_walker.path.push_back(stop);
		r_walker.pause_after = real_t(Math::random(1.0, 3.0));
	}
	r_walker.path.push_back(end);
	if (p_in_place) {
		r_walker.feet = start.lerp(r_walker.path[0], real_t(Math::randf()) * real_t(0.9));
		r_walker.alpha = 1;
	} else {
		r_walker.alpha = 0.01;
	}
	r_walker.facing = side > 0 ? "left" : "right";
	r_walker.ground_snap = StudioScene3D::ground_snap_enabled(area, p_object);
	if (r_walker.ground_snap) {
		// From the lane's start, so one that begins halfway up stairs stands on them.
		const Vector3 from = StudioScene3D::item_transform(p_object).xform(start);
		r_walker.ground_at = StudioScene3D::ground_walk(walk_solids_3d, from, from, floor_height_3d);
	}

	r_walker.sprite = memnew(Sprite3D);
	r_walker.sprite->set_pixel_size(real_t(0.01) * real_t(Math::random(_get_float(preset, "scale_min", 1.0), _get_float(preset, "scale_max", 1.0))));
	r_walker.sprite->set_billboard_mode(StandardMaterial3D::BILLBOARD_FIXED_Y);
	Dictionary who;
	who["character_id"] = r_walker.character_id;
	StudioScene3D::configure_sprite(r_walker.sprite, true, StudioScene3D::sprite_settings(Dictionary(), StudioScene3D::character_record(who)));
	r_walker.sprite->set_texture(r_walker.sheet);
	r_walker.sprite->set_region_enabled(true);
	world_3d_root->add_child(r_walker.sprite);
	if (StudioScene3D::has_character_shadows(area)) {
		r_walker.shadow = StudioScene3D::make_character_shadow();
		world_3d_root->add_child(r_walker.shadow);
	}
	_apply_walker_3d(r_walker, StudioScene3D::item_transform(p_object), false);
	return true;
}

void StudioPlayPage::_apply_walker_3d(Walker3D &r_walker, const Transform3D &p_zone, bool p_moving) {
	Rect2 region;
	bool mirror = false;
	if (!StudioScene3D::character_frame(r_walker.record, r_walker.sheet, r_walker.rpg, r_walker.facing, p_moving, String(), anim_time + r_walker.phase, region, mirror, String(), !free_movement && r_walker.rest.update(p_moving, r_walker.facing))) {
		return;
	}
	r_walker.sprite->set_region_rect(region);
	r_walker.sprite->set_flip_h(mirror);
	const real_t shown = CLAMP(r_walker.alpha, real_t(0), real_t(1)) * r_walker.opacity;
	r_walker.sprite->set_modulate(Color(r_walker.tint, shown));
	Vector3 feet = p_zone.xform(r_walker.feet);
	if (r_walker.ground_snap) {
		if (feet.x != r_walker.ground_at.x || feet.z != r_walker.ground_at.z) {
			r_walker.ground_at = StudioScene3D::ground_walk(walk_solids_3d, r_walker.ground_at, feet, floor_height_3d);
		}
		feet.y = r_walker.ground_at.y;
	}
	StudioScene3D::anchor_sprite(r_walker.sprite, region.size.y, feet);
	// Discard would hide a walker fading in or out, so it blends until opaque.
	const SpriteBase3D::AlphaCutMode cut = shown >= 0.99 ? SpriteBase3D::ALPHA_CUT_DISCARD : SpriteBase3D::ALPHA_CUT_DISABLED;
	if (r_walker.sprite->get_alpha_cut_mode() != cut) {
		r_walker.sprite->set_alpha_cut_mode(cut);
	}
	if (r_walker.shadow) {
		r_walker.shadow->set_position(Vector3(feet.x, StudioScene3D::shadow_height(walk_solids_3d, feet, floor_height_3d), feet.z));
		r_walker.shadow->set_visible(r_walker.alpha >= 0.5 && r_walker.opacity > 0);
	}
}

// Quick Bubbles and Emote Balloons over 3D characters: their head, projected through the 3D camera.
void StudioPlayPage::_draw_overheads_3d() {
	if (overheads.is_empty() || !world_3d_root) {
		return;
	}
	const Camera3D *view_camera = world_3d->get_camera();
	const Ref<Font> font = canvas->get_theme_font(SceneStringName(font), SNAME("Label"));
	const int font_size = canvas->get_theme_font_size(SceneStringName(font_size), SNAME("Label"));
	if (!view_camera || font.is_null()) {
		return;
	}
	for (const KeyValue<String, Overhead> &E : overheads) {
		Vector3 head_3d;
		if (E.key == "player") {
			if (!player_visible) {
				continue;
			}
			head_3d = player_position_3d;
		} else {
			const Actor *actor = actors.getptr(E.key);
			if (!actor || !actor->visible || !actor->present) {
				continue;
			}
			head_3d = actor->feet_3d;
		}
		head_3d.y += 2.0;
		if (view_camera->is_position_behind(head_3d)) {
			continue;
		}
		const Vector2 head = view_camera->unproject_position(head_3d);
		const int size = font_size;
		const Size2 text_size = font->get_multiline_string_size(E.value.text, HORIZONTAL_ALIGNMENT_CENTER, 320 * EDSCALE, size);
		const Vector2 padding = Vector2(8, 4) * EDSCALE;
		const Rect2 box(head - Vector2(text_size.x * 0.5 + padding.x, text_size.y + padding.y * 2), text_size + padding * 2);
		canvas->draw_rect(box, Color(1, 1, 1, 0.92));
		canvas->draw_rect(box, Color(0.1, 0.1, 0.15), false, 2 * EDSCALE);
		canvas->draw_multiline_string(font, box.position + padding + Vector2(0, font->get_ascent(size)), E.value.text, HORIZONTAL_ALIGNMENT_CENTER, text_size.x, size, -1, Color(0.1, 0.1, 0.15));
	}
}

// ---------------------------------------------------------------------------
// Save / Load: six testing slots at user://saves/<installment>/slot_<n>.json, outside the project.

static constexpr int SAVE_SCHEMA_VERSION = 1;
static constexpr const char *TEST_PRESETS_PATH = "res://data/test_presets.json";

String StudioPlayPage::_slot_path(int p_slot) const {
	return vformat("user://saves/%s/slot_%d.json", installment_id.is_empty() ? String("studio") : installment_id, p_slot + 1);
}

Dictionary StudioPlayPage::_read_slot(int p_slot) const {
	Dictionary data;
	_read_json_dict(_slot_path(p_slot), data);
	return data;
}

// Saving needs a running playtest with nothing mid-way: no dialogue, choice, cutscene, fade or event
// (except the Open Save Screen command that opened the popup).
bool StudioPlayPage::_can_save(String &r_reason) const {
	if (!playing || mode == MODE_NONE) {
		r_reason = TTR("Start a playtest to save. Loading works any time.");
	} else if (dialogue_active || awaiting_choice) {
		r_reason = TTR("Can't save during a dialogue or choice.");
	} else if (cutscene_player->is_visible()) {
		r_reason = TTR("Can't save during a cutscene.");
	} else if (fade_state != FADE_NONE) {
		r_reason = TTR("Can't save while the area is changing.");
	} else if (!event_stack.is_empty() && !save_from_event) {
		r_reason = TTR("Can't save while an event is running.");
	} else {
		r_reason = String();
		return true;
	}
	return false;
}

void StudioPlayPage::_open_save_dialog(bool p_from_event) {
	save_from_event = p_from_event;
	_refresh_slots();
	save_dialog->popup_centered();
}

void StudioPlayPage::_refresh_slots() {
	String reason;
	const bool can_save = _can_save(reason);
	save_reason_label->set_text(can_save ? (save_from_event ? TTR("Opened by Open Save Screen. Saving keeps the playtest here; loading resumes without the event.") : TTR("Saves are for testing only and live outside the project.")) : reason);
	for (int i = 0; i < SAVE_SLOTS; i++) {
		const Dictionary slot = _read_slot(i);
		if (slot.is_empty()) {
			slot_labels[i]->set_text(vformat(TTR("Slot %d: (empty)"), i + 1));
		} else {
			const Dictionary where = _get_dict(slot, "area");
			slot_labels[i]->set_text(vformat(TTR("Slot %d: %s - %s"), i + 1, _get_string(where, "id"), _get_string(slot, "saved_at")));
		}
		slot_save_buttons[i]->set_disabled(!can_save);
		slot_load_buttons[i]->set_disabled(slot.is_empty());
	}
}

void StudioPlayPage::_save_slot_pressed(int p_slot) {
	String reason;
	if (!_can_save(reason)) {
		save_reason_label->set_text(reason);
		return;
	}
	if (!_read_slot(p_slot).is_empty()) {
		pending_save_slot = p_slot;
		overwrite_dialog->set_text(vformat(TTR("Slot %d already has a save. Overwrite it?"), p_slot + 1));
		overwrite_dialog->popup_centered();
		return;
	}
	_write_slot(p_slot);
}

void StudioPlayPage::_overwrite_confirmed() {
	if (pending_save_slot >= 0) {
		_write_slot(pending_save_slot);
	}
	pending_save_slot = -1;
}

// The area, the player, switches, variables, items, quests, mood, screen tint and music.
void StudioPlayPage::_write_slot(int p_slot) {
	Dictionary where;
	where["kind"] = area_kind; // "scene" or "map" (3D areas too).
	where["id"] = area_id;
	Dictionary player;
	player["character_id"] = player_id;
	player["character_override"] = player_overridden;
	player["x"] = player_position.x;
	player["y"] = player_position.y;
	player["facing"] = facing;
	if (mode == MODE_SCENE_3D) {
		// Milestone 3: optional, so 2D saves and older readers are unaffected.
		Array position_3d;
		position_3d.push_back(player_position_3d.x);
		position_3d.push_back(player_position_3d.y);
		position_3d.push_back(player_position_3d.z);
		player["position_3d"] = position_3d;
	}
	Array mood;
	for (int i = 0; i < 6; i++) {
		mood.push_back(mood_amounts[i]);
	}
	Dictionary data;
	data["schema_version"] = SAVE_SCHEMA_VERSION;
	data["saved_at"] = Time::get_singleton()->get_datetime_string_from_system(false, true);
	data["area"] = where;
	data["player"] = player;
	data["switches"] = run_flags;
	data["variables"] = run_counters;
	data["items"] = run_items;
	data["quests"] = run_quests;
	data["mood"] = mood;
	data["mood_tint"] = mood_tint.to_html(false);
	data["screen_tint"] = screen_tint.to_html(true);
	data["music"] = current_music;
	Dictionary speeds; // Milestone 3 QoL: set_speed multipliers.
	for (const KeyValue<String, real_t> &E : speed_multipliers) {
		speeds[E.key] = E.value;
	}
	data["speed_multipliers"] = speeds;
	data["input_locked"] = input_locked;
	if (mode == MODE_SCENE_3D) {
		data["camera_3d"] = director.snapshot(); // A slide in progress is saved at its end.
		data["weather_3d"] = StudioWeather3D::state_to_dict(weather_fx.get_state());
		if (!movement_override_3d.is_empty()) {
			data["movement_3d"] = movement_override_3d; // Set 3D Movement Mode, still in effect.
		}
	}

	const String path = _slot_path(p_slot);
	DirAccess::make_dir_recursive_absolute(path.get_base_dir());
	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE, &err);
	if (file.is_null() || !file->store_string(JSON::stringify(data, "\t", false) + "\n")) {
		_log(vformat(TTR("Couldn't write %s (error %d)."), path, file.is_null() ? err : ERR_FILE_CANT_WRITE), LOG_ERROR);
		return;
	}
	file->close();
	_log(vformat(TTR("Saved to slot %d."), p_slot + 1), LOG_STATE);
	_refresh_slots();
}

// Starts a playtest at the saved spot, without the area's on_enter triggers.
void StudioPlayPage::_load_slot_pressed(int p_slot) {
	const Dictionary data = _read_slot(p_slot);
	if (data.is_empty()) {
		return;
	}
	const Dictionary where = _get_dict(data, "area");
	const Dictionary player = _get_dict(data, "player");
	save_dialog->hide();
	event_wait = WAIT_NONE; // A loading save_screen command doesn't resume its event.
	save_from_event = false;
	suppress_on_enter = true;
	const bool ok = _launch(_get_string(where, "kind"), _get_string(where, "id"), String(), _get_string(player, "character_id"), _get_dict(data, "switches"), _get_dict(data, "variables"), _get_dict(data, "items"), vformat(TTR("Loaded slot %d."), p_slot + 1), _get_bool(player, "character_override", false));
	suppress_on_enter = false;
	if (!ok) {
		return;
	}
	run_quests = _get_dict(data, "quests");
	input_locked = _get_bool(data, "input_locked", false);
	speed_multipliers.clear();
	const Dictionary speeds = _get_dict(data, "speed_multipliers");
	const Array speed_keys = speeds.keys();
	for (int i = 0; i < speed_keys.size(); i++) {
		const Variant value = speeds[speed_keys[i]];
		if (value.get_type() == Variant::INT || value.get_type() == Variant::FLOAT) {
			speed_multipliers[String(speed_keys[i])] = CLAMP(real_t(double(value)), real_t(0.1), real_t(10.0));
		}
	}
	player_position = Vector2(_get_float(player, "x", player_position.x), _get_float(player, "y", player_position.y));
	const String saved_facing = _get_string(player, "facing");
	if (!saved_facing.is_empty()) {
		facing = saved_facing;
	}
	if (mode == MODE_SCENE_3D) {
		// Milestone 3: a 3D save puts the player and camera back; an older save keeps the spawn.
		if (player.has("position_3d")) {
			player_position_3d = StudioScene3D::get_vec3(player, "position_3d", player_position_3d);
		}
		const Dictionary camera_3d = _get_dict(data, "camera_3d");
		if (!camera_3d.is_empty()) {
			director.restore(camera_3d);
		} else if (camera_follows_player) {
			StudioCameraDirector::Shot shot = director.get_shot();
			shot.position = _camera_point_3d("player") + camera_follow_offset;
			director.cut(shot);
			director.set_follow(true, "player", camera_follow_offset, FOLLOW_SMOOTHING_3D);
		}
		player_falling_3d = false;
		fall_speed_3d = 0;
		const String saved_movement = _get_string(data, "movement_3d");
		if (saved_movement == "side" || saved_movement == "free") {
			movement_override_3d = saved_movement;
			_set_movement_3d(saved_movement);
		}
		_sync_sprites_3d();
		_update_camera_3d(0);
		// The saved weather; an older save keeps the area's default.
		const Dictionary saved_weather = _get_dict(data, "weather_3d");
		weather_fx.update(0, _weather_focus_3d());
		if (!saved_weather.is_empty()) {
			weather_fx.set_weather(StudioWeather3D::state_from_dict(saved_weather), 0);
		}
	}
	arrived_door = String();
	snap_camera = true;
	const Array mood = _get_array(data, "mood");
	for (int i = 0; i < 6 && i < mood.size(); i++) {
		mood_amounts[i] = mood[i];
		mood_targets[i] = mood_amounts[i];
	}
	if (!_get_string(data, "mood_tint").is_empty()) {
		mood_tint = Color::html(_get_string(data, "mood_tint"));
		mood_tint_target = mood_tint;
	}
	if (!_get_string(data, "screen_tint").is_empty()) {
		screen_tint = Color::html(_get_string(data, "screen_tint"));
		screen_tint_target = screen_tint;
	}
	const String music = _get_string(data, "music");
	if (!music.is_empty()) {
		_play_music(music);
	}
}

// ---------------------------------------------------------------------------
// Test presets (res://data/test_presets.json). Switch, variable and item lists are edited as
// "id = value" lines.

// "id = value" lines from a {id: value} map; switches show ON / OFF.
static String _preset_lines(const Dictionary &p_map, bool p_switches) {
	PackedStringArray lines;
	const Array keys = p_map.keys();
	for (int i = 0; i < keys.size(); i++) {
		const Variant value = p_map[keys[i]];
		lines.push_back(vformat("%s = %s", String(keys[i]), p_switches ? (bool(value) ? String("ON") : String("OFF")) : String::num_int64(int(value))));
	}
	return String("\n").join(lines);
}

// Parses "id = value" lines. Switches take ON / OFF / true / false; the others take integers.
static Dictionary _parse_preset_lines(const String &p_text, bool p_switches) {
	Dictionary map;
	for (const String &line : p_text.split("\n", false)) {
		const int at = line.find("=");
		if (at <= 0) {
			continue;
		}
		const String id = line.substr(0, at).strip_edges();
		const String value = line.substr(at + 1).strip_edges().to_lower();
		if (!id.is_valid_ascii_identifier()) {
			continue;
		}
		if (p_switches) {
			map[id] = value == "on" || value == "true" || value == "1";
		} else if (value.is_valid_int()) {
			map[id] = value.to_int();
		}
	}
	return map;
}

void StudioPlayPage::set_installment_id(const String &p_installment_id) {
	installment_id = p_installment_id; // Save slots go under user://saves/<installment>.
}

void StudioPlayPage::set_dirty_callback(const Callable &p_callback) {
	dirty_callback = p_callback;
}

bool StudioPlayPage::save_if_dirty(String &r_summary) {
	if (!presets_dirty) {
		return true;
	}
	if (!_save_presets()) {
		return false;
	}
	r_summary = vformat(TTR("Saved %s."), TEST_PRESETS_PATH);
	return true;
}

void StudioPlayPage::_set_presets_dirty(bool p_dirty) {
	presets_dirty = p_dirty;
	if (dirty_callback.is_valid()) {
		dirty_callback.call();
	}
}

void StudioPlayPage::_load_presets() {
	presets_file = Dictionary();
	_read_json_dict(TEST_PRESETS_PATH, presets_file);
	test_presets = Array();
	const Array rows = _get_array(presets_file, "presets");
	for (int i = 0; i < rows.size(); i++) {
		if (rows[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary preset = Dictionary(rows[i]).duplicate(true);
		preset["name"] = _get_string(preset, "name");
		preset["chapter"] = CLAMP(_get_int(preset, "chapter", 1), 1, 99);
		preset["kind"] = _get_string(preset, "kind") == "map" ? "map" : "scene";
		preset["area_id"] = _get_string(preset, "area_id");
		preset["door"] = _get_string(preset, "door");
		preset["switches"] = _get_dict(preset, "switches");
		preset["variables"] = _get_dict(preset, "variables");
		preset["items"] = _get_dict(preset, "items");
		test_presets.push_back(preset);
	}
	_set_presets_dirty(false);
	_rebuild_preset_list();
	_select_preset(MIN(current_preset, test_presets.size() - 1));
}

bool StudioPlayPage::_save_presets() {
	PackedStringArray problems;
	for (int i = 0; i < test_presets.size(); i++) {
		const Dictionary preset = test_presets[i];
		if (_get_string(preset, "name").is_empty()) {
			problems.push_back(vformat(TTR("Preset %d has no name."), i + 1));
		}
		if (_get_string(preset, "area_id").is_empty()) {
			problems.push_back(vformat(TTR("Preset \"%s\" has no start area."), _get_string(preset, "name")));
		}
	}
	if (!problems.is_empty()) {
		EditorNode::get_singleton()->show_warning(String("\n").join(problems), TTR("Test Presets Not Saved"));
		return false;
	}
	Dictionary data = presets_file.duplicate(true);
	data["schema_version"] = int(data.get("schema_version", 1));
	data["presets"] = test_presets.duplicate(true);
	if (!DirAccess::dir_exists_absolute("res://data")) {
		DirAccess::make_dir_recursive_absolute("res://data");
	}
	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(TEST_PRESETS_PATH, FileAccess::WRITE, &err);
	if (file.is_null() || !file->store_string(JSON::stringify(data, "\t", false) + "\n")) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Couldn't write %s (error %d)."), TEST_PRESETS_PATH, file.is_null() ? err : ERR_FILE_CANT_WRITE));
		return false;
	}
	file->close();
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(TEST_PRESETS_PATH);
	}
	presets_file = data;
	_set_presets_dirty(false);
	return true;
}

Dictionary StudioPlayPage::_get_preset() const {
	return (current_preset >= 0 && current_preset < test_presets.size()) ? Dictionary(test_presets[current_preset]) : Dictionary();
}

void StudioPlayPage::_rebuild_preset_list() {
	preset_list->clear();
	for (int i = 0; i < test_presets.size(); i++) {
		const Dictionary preset = test_presets[i];
		preset_list->add_item(vformat(TTR("Ch %d: %s"), int(preset["chapter"]), _get_string(preset, "name")));
	}
}

void StudioPlayPage::_select_preset(int p_index) {
	current_preset = (p_index >= 0 && p_index < test_presets.size()) ? p_index : -1;
	if (current_preset >= 0) {
		preset_list->select(current_preset);
	} else {
		preset_list->deselect_all();
	}
	preset_fields->set_visible(current_preset >= 0);
	delete_preset_button->set_disabled(current_preset < 0);
	launch_preset_button->set_disabled(current_preset < 0);
	const Dictionary preset = _get_preset();
	if (preset.is_empty()) {
		return;
	}
	updating_preset = true;
	preset_name_edit->set_text(preset["name"]);
	preset_chapter_spin->set_value_no_signal(preset["chapter"]);
	preset_door_edit->set_text(preset["door"]);
	preset_switches_edit->set_text(_preset_lines(preset["switches"], true));
	preset_variables_edit->set_text(_preset_lines(preset["variables"], false));
	preset_items_edit->set_text(_preset_lines(preset["items"], false));
	updating_preset = false;
	_fill_preset_area_option(preset);
}

void StudioPlayPage::_preset_selected(int p_index) {
	_select_preset(p_index);
}

// Every scene and map from the launch bar's Start Target list; a preset's area that's gone is kept.
void StudioPlayPage::_fill_preset_area_option(const Dictionary &p_preset) {
	preset_area_option->clear();
	int selected = -1;
	for (int i = 0; i < start_targets.size(); i++) {
		const Dictionary target = start_targets[i];
		preset_area_option->add_item(vformat(String(target["kind"]) == "map" ? TTR("Map: %s") : TTR("Scene: %s"), String(target["id"])));
		preset_area_option->set_item_metadata(-1, target);
		if (String(target["kind"]) == _get_string(p_preset, "kind") && String(target["id"]) == _get_string(p_preset, "area_id")) {
			selected = preset_area_option->get_item_count() - 1;
		}
	}
	if (selected < 0 && !_get_string(p_preset, "area_id").is_empty()) {
		Dictionary missing;
		missing["kind"] = p_preset["kind"];
		missing["id"] = p_preset["area_id"];
		preset_area_option->add_item(vformat(TTR("%s (missing)"), _get_string(p_preset, "area_id")));
		preset_area_option->set_item_metadata(-1, missing);
		selected = preset_area_option->get_item_count() - 1;
	}
	preset_area_option->select(MAX(selected, 0));
}

void StudioPlayPage::_new_preset() {
	Dictionary preset;
	preset["name"] = vformat(TTR("Preset %d"), test_presets.size() + 1);
	preset["chapter"] = 1;
	const int target = target_option->get_selected();
	const Dictionary start = (target >= 0 && target < start_targets.size()) ? Dictionary(start_targets[target]) : Dictionary();
	preset["kind"] = start.get("kind", "scene");
	preset["area_id"] = start.get("id", String());
	preset["door"] = "";
	preset["switches"] = Dictionary();
	preset["variables"] = Dictionary();
	preset["items"] = Dictionary();
	test_presets.push_back(preset);
	_rebuild_preset_list();
	_select_preset(test_presets.size() - 1);
	_set_presets_dirty(true);
	preset_name_edit->grab_focus();
	preset_name_edit->select_all();
}

// A new preset from the launch bar: its Start Target, Begin At, and the switches ticked differently
// from their defaults.
void StudioPlayPage::_save_as_preset() {
	_new_preset();
	Dictionary preset = _get_preset();
	preset["door"] = spawn_option->get_selected() >= 0 ? String(spawn_option->get_item_metadata(spawn_option->get_selected())) : String();
	Dictionary switches;
	const Array flags = flag_defaults.keys();
	for (int i = 0; i < flags.size() && i < flag_checks.size(); i++) {
		if (flag_checks[i]->is_pressed() != bool(flag_defaults[flags[i]])) {
			switches[flags[i]] = flag_checks[i]->is_pressed();
		}
	}
	preset["switches"] = switches;
	_select_preset(current_preset);
}

void StudioPlayPage::_delete_preset_pressed() {
	const Dictionary preset = _get_preset();
	if (preset.is_empty()) {
		return;
	}
	delete_preset_dialog->set_text(vformat(TTR("Delete the test preset \"%s\"?"), _get_string(preset, "name")));
	delete_preset_dialog->popup_centered();
}

void StudioPlayPage::_delete_preset_confirmed() {
	if (current_preset < 0 || current_preset >= test_presets.size()) {
		return;
	}
	const int index = current_preset;
	test_presets.remove_at(index);
	_rebuild_preset_list();
	_select_preset(MIN(index, test_presets.size() - 1));
	_set_presets_dirty(true);
}

void StudioPlayPage::_launch_preset() {
	const Dictionary preset = _get_preset();
	if (preset.is_empty()) {
		return;
	}
	_launch(preset["kind"], preset["area_id"], preset["door"], String(), preset["switches"], preset["variables"], preset["items"], vformat(TTR("Test preset: %s (chapter %d)"), _get_string(preset, "name"), int(preset["chapter"])));
}

void StudioPlayPage::_preset_name_changed(const String &p_text) {
	Dictionary preset = _get_preset();
	if (updating_preset || preset.is_empty()) {
		return;
	}
	preset["name"] = p_text.strip_edges();
	preset_list->set_item_text(current_preset, vformat(TTR("Ch %d: %s"), int(preset["chapter"]), _get_string(preset, "name")));
	_set_presets_dirty(true);
}

void StudioPlayPage::_preset_chapter_changed(double p_value) {
	Dictionary preset = _get_preset();
	if (updating_preset || preset.is_empty()) {
		return;
	}
	preset["chapter"] = int(p_value);
	preset_list->set_item_text(current_preset, vformat(TTR("Ch %d: %s"), int(preset["chapter"]), _get_string(preset, "name")));
	_set_presets_dirty(true);
}

void StudioPlayPage::_preset_area_selected(int p_index) {
	Dictionary preset = _get_preset();
	if (updating_preset || preset.is_empty() || p_index < 0) {
		return;
	}
	const Dictionary target = preset_area_option->get_item_metadata(p_index);
	preset["kind"] = target.get("kind", "scene");
	preset["area_id"] = target.get("id", String());
	_set_presets_dirty(true);
}

void StudioPlayPage::_preset_door_changed(const String &p_text) {
	Dictionary preset = _get_preset();
	if (updating_preset || preset.is_empty()) {
		return;
	}
	preset["door"] = p_text.strip_edges();
	_set_presets_dirty(true);
}

void StudioPlayPage::_preset_lines_changed(TextEdit *p_edit, const String &p_key) {
	Dictionary preset = _get_preset();
	if (updating_preset || preset.is_empty()) {
		return;
	}
	preset[p_key] = _parse_preset_lines(p_edit->get_text(), p_key == "switches");
	_set_presets_dirty(true);
}

// ---------------------------------------------------------------------------

void StudioPlayPage::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (is_visible_in_tree()) {
				if (!playing) {
					_load_project_data(true); // Refresh the start targets, players and flags.
					if (!presets_dirty) {
						_load_presets(); // Unsaved preset edits are kept.
					}
				}
			} else if (playing) {
				_stop(); // Leaving the Play tab stops the playtest and its sound.
			}
		} break;
		case NOTIFICATION_PROCESS: {
			if (playing) {
				_update(get_process_delta_time());
			}
		} break;
	}
}

StudioPlayPage::StudioPlayPage() {
	// Two framed columns with a draggable split: the launch bar and the game view.
	HSplitContainer *columns = StudioUI::make_columns();
	add_child(columns);

	// Left column: launch and test bar. It scrolls, so its height can never exceed the page: an
	// autowrapped label's minimum height grows with its text, and a taller left column used to stretch
	// the whole page, which made the 16:9 game view grow (the camera seemed to zoom in line by line).
	VSplitContainer *left_split = memnew(VSplitContainer); // Launch bar over the log; drag to resize.
	left_split->set_custom_minimum_size(Size2(220, 0) * EDSCALE);
	columns->add_child(left_split);
	ScrollContainer *left_scroll = memnew(ScrollContainer);
	left_scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	left_scroll->set_v_size_flags(SIZE_EXPAND_FILL);
	left_split->add_child(StudioUI::frame(left_scroll));
	VBoxContainer *left = memnew(VBoxContainer);
	left->set_h_size_flags(SIZE_EXPAND_FILL);
	left_scroll->add_child(left);

	const auto add_label = [&](const String &p_text) {
		Label *label = memnew(Label);
		label->set_text(p_text);
		left->add_child(label);
	};

	add_label(TTRC("Start Target"));
	target_option = memnew(OptionButton);
	target_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioPlayPage::_target_selected));
	left->add_child(target_option);

	add_label(TTRC("Begin At"));
	spawn_option = memnew(OptionButton);
	spawn_option->set_tooltip_text(TTRC("The Player start, or one of the area's doors (as if arriving through it)."));
	left->add_child(spawn_option);

	HBoxContainer *buttons = memnew(HBoxContainer);
	left->add_child(buttons);
	play_button = memnew(Button);
	play_button->set_text(TTRC("Play"));
	play_button->set_h_size_flags(SIZE_EXPAND_FILL);
	play_button->connect(SceneStringName(pressed), callable_mp(this, &StudioPlayPage::_play_pressed));
	buttons->add_child(play_button);
	stop_button = memnew(Button);
	stop_button->set_text(TTRC("Stop"));
	stop_button->set_h_size_flags(SIZE_EXPAND_FILL);
	stop_button->set_disabled(true);
	stop_button->connect(SceneStringName(pressed), callable_mp(this, &StudioPlayPage::_stop_pressed));
	buttons->add_child(stop_button);

	debug_check = memnew(CheckBox);
	debug_check->set_text(TTRC("Show zones, floor and collision"));
	debug_check->set_pressed(true);
	left->add_child(debug_check);

	left->add_child(memnew(HSeparator));
	HBoxContainer *flags_header = memnew(HBoxContainer);
	left->add_child(flags_header);
	Label *flags_label = memnew(Label);
	flags_label->set_text(TTRC("Switch Overrides"));
	flags_label->set_h_size_flags(SIZE_EXPAND_FILL);
	flags_header->add_child(flags_label);
	Button *reset_flags = memnew(Button);
	reset_flags->set_text(TTRC("Reset"));
	reset_flags->set_tooltip_text(TTRC("Set every switch back to its Database default."));
	reset_flags->connect(SceneStringName(pressed), callable_mp(this, &StudioPlayPage::_reset_flags));
	flags_header->add_child(reset_flags);
	ScrollContainer *flag_scroll = memnew(ScrollContainer);
	flag_scroll->set_custom_minimum_size(Size2(0, 140) * EDSCALE);
	flag_scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	left->add_child(StudioUI::frame(flag_scroll));
	flag_box = memnew(VBoxContainer);
	flag_box->set_h_size_flags(SIZE_EXPAND_FILL);
	flag_scroll->add_child(flag_box);

	Button *save_load_button = memnew(Button);
	save_load_button->set_text(TTRC("Save / Load..."));
	save_load_button->set_tooltip_text(TTRC("Six testing save slots (user://saves). Loading starts a playtest at the saved spot."));
	save_load_button->connect(SceneStringName(pressed), callable_mp(this, &StudioPlayPage::_open_save_dialog).bind(false));
	left->add_child(save_load_button);

	// Test presets: chapter jumps with a start area, switches, variables and items.
	VBoxContainer *presets_box = memnew(VBoxContainer);
	left->add_child(StudioUI::frame(presets_box));
	Label *presets_heading = memnew(Label);
	presets_heading->set_text(TTRC("Test Presets"));
	presets_box->add_child(presets_heading);
	preset_list = memnew(ItemList);
	preset_list->set_custom_minimum_size(Size2(0, 90) * EDSCALE);
	preset_list->connect(SceneStringName(item_selected), callable_mp(this, &StudioPlayPage::_preset_selected));
	preset_list->connect("item_activated", callable_mp(this, &StudioPlayPage::_launch_preset).unbind(1));
	presets_box->add_child(preset_list);
	HBoxContainer *preset_buttons = memnew(HBoxContainer);
	presets_box->add_child(preset_buttons);
	Button *new_preset = memnew(Button);
	new_preset->set_text(TTRC("New"));
	new_preset->connect(SceneStringName(pressed), callable_mp(this, &StudioPlayPage::_new_preset));
	preset_buttons->add_child(new_preset);
	Button *save_as_preset = memnew(Button);
	save_as_preset->set_text(TTRC("Save as Preset"));
	save_as_preset->set_tooltip_text(TTRC("A new preset from the Start Target, Begin At and switch overrides above."));
	save_as_preset->connect(SceneStringName(pressed), callable_mp(this, &StudioPlayPage::_save_as_preset));
	preset_buttons->add_child(save_as_preset);
	delete_preset_button = memnew(Button);
	delete_preset_button->set_text(TTRC("Delete"));
	StudioUI::style_delete_button(delete_preset_button);
	delete_preset_button->connect(SceneStringName(pressed), callable_mp(this, &StudioPlayPage::_delete_preset_pressed));
	preset_buttons->add_child(delete_preset_button);
	launch_preset_button = memnew(Button);
	launch_preset_button->set_text(TTRC("Launch"));
	launch_preset_button->connect(SceneStringName(pressed), callable_mp(this, &StudioPlayPage::_launch_preset));
	presets_box->add_child(launch_preset_button);

	GridContainer *preset_grid = memnew(GridContainer);
	preset_grid->set_columns(2);
	presets_box->add_child(preset_grid);
	preset_fields = preset_grid;
	const auto add_preset_row = [&](const String &p_label, Control *p_field) {
		Label *label = memnew(Label);
		label->set_text(p_label);
		preset_grid->add_child(label);
		p_field->set_h_size_flags(SIZE_EXPAND_FILL);
		preset_grid->add_child(p_field);
	};
	preset_name_edit = memnew(LineEdit);
	preset_name_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioPlayPage::_preset_name_changed));
	add_preset_row(TTRC("Name"), preset_name_edit);
	preset_chapter_spin = memnew(SpinBox);
	preset_chapter_spin->set_min(1);
	preset_chapter_spin->set_max(99);
	preset_chapter_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioPlayPage::_preset_chapter_changed));
	add_preset_row(TTRC("Chapter"), preset_chapter_spin);
	preset_area_option = memnew(OptionButton);
	preset_area_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioPlayPage::_preset_area_selected));
	add_preset_row(TTRC("Start Area"), preset_area_option);
	preset_door_edit = memnew(LineEdit);
	preset_door_edit->set_placeholder(TTRC("(Player start)"));
	preset_door_edit->set_tooltip_text(TTRC("A Door ID in the start area to arrive at, or empty for its Player start."));
	preset_door_edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioPlayPage::_preset_door_changed));
	add_preset_row(TTRC("Door"), preset_door_edit);
	const auto make_lines = [&](const String &p_placeholder, const String &p_key) {
		TextEdit *edit = memnew(TextEdit);
		edit->set_custom_minimum_size(Size2(0, 60) * EDSCALE);
		edit->set_placeholder(p_placeholder);
		edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioPlayPage::_preset_lines_changed).bind(edit, p_key));
		return edit;
	};
	preset_switches_edit = make_lines(TTR("rm_ch01_met_nova = ON\n(one switch per line)"), "switches");
	add_preset_row(TTRC("Switches"), preset_switches_edit);
	preset_variables_edit = make_lines(TTR("rm_ch01_trust = 3"), "variables");
	add_preset_row(TTRC("Variables"), preset_variables_edit);
	preset_items_edit = make_lines(TTR("rm_item_dorm_key = 1"), "items");
	add_preset_row(TTRC("Items"), preset_items_edit);

	left->add_child(memnew(HSeparator));
	status_label = memnew(Label);
	status_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	left->add_child(status_label);
	VBoxContainer *log_box = memnew(VBoxContainer);
	log_box->set_v_size_flags(SIZE_EXPAND_FILL);
	left_split->add_child(StudioUI::frame(log_box));
	Label *log_heading = memnew(Label);
	log_heading->set_text(TTRC("Playtest Log"));
	log_box->add_child(log_heading);
	log_label = memnew(RichTextLabel);
	log_label->set_use_bbcode(true);
	log_label->set_scroll_follow(true);
	log_label->set_selection_enabled(true);
	log_label->set_v_size_flags(SIZE_EXPAND_FILL);
	log_label->set_custom_minimum_size(Size2(0, 120) * EDSCALE);
	log_box->add_child(log_label);

	// Main runtime viewport: 16:9, with the dialogue box over its lower part.
	AspectRatioContainer *frame = memnew(AspectRatioContainer);
	frame->set_ratio(16.0 / 9.0);
	frame->set_stretch_mode(AspectRatioContainer::STRETCH_FIT);
	frame->set_h_size_flags(SIZE_EXPAND_FILL);
	frame->set_v_size_flags(SIZE_EXPAND_FILL);
	columns->add_child(StudioUI::frame(frame)); // Canvas frame.

	// Milestone 3 Part 2b: the 3D world of "world": "3d" areas, behind the canvas in the same 16:9 rect.
	// No orbit, fly or grid; the camera is set from the camera director every frame.
	world_3d = memnew(StudioPropViewport);
	world_3d->set_navigation_enabled(false);
	world_3d->set_grid_visible(false);
	world_3d->set_mouse_filter(MOUSE_FILTER_IGNORE);
	world_3d->set_focus_mode(FOCUS_NONE);
	world_3d->hide();
	frame->add_child(world_3d);

	canvas = memnew(Control);
	canvas->set_custom_minimum_size(Size2(480, 270) * EDSCALE);
	canvas->set_clip_contents(true);
	canvas->set_focus_mode(FOCUS_ALL); // Keys go to the game while it has focus.
	canvas->set_texture_filter(TEXTURE_FILTER_NEAREST);
	canvas->connect(SceneStringName(draw), callable_mp(this, &StudioPlayPage::_canvas_draw));
	canvas->connect(SceneStringName(gui_input), callable_mp(this, &StudioPlayPage::_canvas_gui_input));
	canvas->connect(SceneStringName(focus_entered), callable_mp((CanvasItem *)canvas, &CanvasItem::queue_redraw));
	canvas->connect(SceneStringName(focus_exited), callable_mp((CanvasItem *)canvas, &CanvasItem::queue_redraw));
	frame->add_child(canvas);
	// Stage 4D: shader-drawn god rays and lights (add-blended), then the atmosphere shader, then the
	// sharp HUD, all over the canvas.
	ray_layer = StudioFx::add_light_layer(canvas, true);
	ray_layer->connect(SceneStringName(draw), callable_mp(this, &StudioPlayPage::_draw_ray_layer));
	light_layer = StudioFx::add_light_layer(canvas, false);
	light_layer->connect(SceneStringName(draw), callable_mp(this, &StudioPlayPage::_draw_light_layer));
	atmosphere_overlay = StudioFx::add_atmosphere_overlay(canvas);
	hud_layer = memnew(Control);
	hud_layer->set_mouse_filter(MOUSE_FILTER_IGNORE);
	hud_layer->connect(SceneStringName(draw), callable_mp(this, &StudioPlayPage::_draw_hud));
	canvas->add_child(hud_layer);
	hud_layer->set_anchors_and_offsets_preset(PRESET_FULL_RECT);
	screen_layer = memnew(StudioScreenLayer);
	canvas->add_child(screen_layer);
	screen_layer->set_anchors_and_offsets_preset(PRESET_FULL_RECT);

	// The code-drawn box (shared with the Dialogue tab); `& <BOX_ID>` lines swap in a 9-slice frame.
	box_default_style = StudioDialogueBoxes::make_editor_default_style();
	dialogue_panel = memnew(PanelContainer);
	dialogue_panel->add_theme_style_override(SceneStringName(panel), box_default_style);
	dialogue_panel->set_mouse_filter(MOUSE_FILTER_PASS);
	canvas->add_child(dialogue_panel);
	dialogue_panel->set_anchors_and_offsets_preset(PRESET_BOTTOM_WIDE);
	dialogue_panel->set_offset(SIDE_LEFT, 16 * EDSCALE);
	dialogue_panel->set_offset(SIDE_RIGHT, -16 * EDSCALE);
	dialogue_panel->set_offset(SIDE_TOP, -190 * EDSCALE);
	dialogue_panel->set_offset(SIDE_BOTTOM, -16 * EDSCALE);
	dialogue_panel->set_v_grow_direction(GROW_DIRECTION_BEGIN); // Extra choices make the box taller upward, not off-screen.
	dialogue_panel->hide();

	HBoxContainer *box_row = memnew(HBoxContainer);
	dialogue_panel->add_child(box_row);
	portrait_atlas.instantiate();
	portrait_rect = memnew(TextureRect);
	portrait_rect->set_custom_minimum_size(Size2(PORTRAIT_CELL, PORTRAIT_CELL) * EDSCALE);
	portrait_rect->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
	portrait_rect->set_stretch_mode(TextureRect::STRETCH_KEEP_ASPECT_CENTERED);
	box_row->add_child(portrait_rect);
	VBoxContainer *box_text = memnew(VBoxContainer);
	box_text->set_h_size_flags(SIZE_EXPAND_FILL);
	box_row->add_child(box_text);
	speaker_label = memnew(Label);
	speaker_label->add_theme_color_override(SceneStringName(font_color), Color(1.0, 0.85, 0.4));
	box_text->add_child(speaker_label);
	text_label = memnew(Label);
	text_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	text_label->set_v_size_flags(SIZE_EXPAND_FILL);
	text_label->set_vertical_alignment(VERTICAL_ALIGNMENT_TOP);
	text_label->add_theme_color_override(SceneStringName(font_color), Color(1, 1, 1));
	box_text->add_child(text_label);
	// Choices stack vertically so 3-4 long options never squeeze side by side.
	choice_box = memnew(VBoxContainer);
	box_text->add_child(choice_box);

	// Cutscene videos play over the whole game view.
	cutscene_player = memnew(VideoStreamPlayer);
	cutscene_player->set_expand(true);
	cutscene_player->set_mouse_filter(MOUSE_FILTER_IGNORE);
	canvas->add_child(cutscene_player);
	cutscene_player->set_anchors_and_offsets_preset(PRESET_FULL_RECT);
	cutscene_player->hide();

	// No editor-theme focus ring (blue) on the game view or its HUD: keys go to the canvas, which stays
	// focusable, and nothing inside it takes focus.
	_strip_focus_rings(canvas, true);

	type_timer = memnew(Timer);
	type_timer->set_wait_time(1.0 / PREVIEW_FPS);
	type_timer->connect("timeout", callable_mp(this, &StudioPlayPage::_type_tick));
	add_child(type_timer);

	music_player = memnew(AudioStreamPlayer);
	add_child(music_player);
	sfx_player = memnew(AudioStreamPlayer);
	add_child(sfx_player);
	voice_player = memnew(AudioStreamPlayer);
	add_child(voice_player);

	// Save / Load popup: one row per slot.
	save_dialog = memnew(AcceptDialog);
	save_dialog->set_title(TTRC("Save / Load"));
	save_dialog->set_ok_button_text(TTRC("Close"));
	save_dialog->set_exclusive(false);
	add_child(save_dialog);
	VBoxContainer *save_body = memnew(VBoxContainer);
	save_dialog->add_child(save_body);
	save_reason_label = memnew(Label);
	save_reason_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	save_reason_label->set_custom_minimum_size(Size2(420, 0) * EDSCALE);
	save_body->add_child(save_reason_label);
	GridContainer *slot_grid = memnew(GridContainer);
	slot_grid->set_columns(3);
	save_body->add_child(StudioUI::frame(slot_grid));
	for (int i = 0; i < SAVE_SLOTS; i++) {
		slot_labels[i] = memnew(Label);
		slot_labels[i]->set_h_size_flags(SIZE_EXPAND_FILL);
		slot_grid->add_child(slot_labels[i]);
		slot_save_buttons[i] = memnew(Button);
		slot_save_buttons[i]->set_text(TTRC("Save"));
		slot_save_buttons[i]->connect(SceneStringName(pressed), callable_mp(this, &StudioPlayPage::_save_slot_pressed).bind(i));
		slot_grid->add_child(slot_save_buttons[i]);
		slot_load_buttons[i] = memnew(Button);
		slot_load_buttons[i]->set_text(TTRC("Load"));
		slot_load_buttons[i]->connect(SceneStringName(pressed), callable_mp(this, &StudioPlayPage::_load_slot_pressed).bind(i));
		slot_grid->add_child(slot_load_buttons[i]);
	}
	overwrite_dialog = memnew(ConfirmationDialog);
	overwrite_dialog->set_title(TTRC("Overwrite Save"));
	overwrite_dialog->set_ok_button_text(TTRC("Overwrite"));
	overwrite_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioPlayPage::_overwrite_confirmed));
	save_dialog->add_child(overwrite_dialog); // A child of the popup, so it opens over it.

	delete_preset_dialog = memnew(ConfirmationDialog);
	delete_preset_dialog->set_title(TTRC("Delete Preset"));
	delete_preset_dialog->set_ok_button_text(TTRC("Delete"));
	StudioUI::style_delete_button(delete_preset_dialog->get_ok_button());
	delete_preset_dialog->connect(SceneStringName(confirmed), callable_mp(this, &StudioPlayPage::_delete_preset_confirmed));
	add_child(delete_preset_dialog);

	set_process(false);
	_stop();
	_select_preset(-1);
}
