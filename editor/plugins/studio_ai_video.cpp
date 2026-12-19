/**************************************************************************/
/*  studio_ai_video.cpp                                                   */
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

#include "studio_ai.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/math/math_funcs.h"
#include "core/os/os.h"
#include "core/templates/hash_set.h"
#include "editor/plugins/studio_scene3d_builder.h"

// render_event_video. runtime/tools/ai/video_run.gd plays an event in the real game runner, in its own sandboxed
// off-screen process, saving PNG frames that ffmpeg (if installed) turns into an .ogv. This side resolves the
// settings (tool arguments over the event's "render" block over the defaults), refuses what can't work, and
// starts the job. get_job_status / cancel_job (studio_ai_render.cpp) follow it.

namespace {

constexpr const char *VIDEO_SCRIPT = "res://runtime/tools/ai/video_run.gd";
constexpr const char *VIDEO_DIR = "res://.tmp/video";
constexpr const char *LOCK_PATH = "res://.tmp/video/render.lock";
constexpr const char *VIDEO_SANDBOX_PREFIX = "studio_vid_";
constexpr double PNG_RATIO = 0.75; // Of width x height x 3, as in video_run.gd.
constexpr int64_t RESERVE_BYTES = 1 << 30;
const char *UNSUPPORTED_COMMANDS[] = { "cutscene", "minigame", "save_screen", "title_screen" };
const char *RENDER_KEYS[] = { "area", "fps", "resolution", "start_command", "end_command", "max_seconds", "include_ui", "seed", "dialogue_seconds", "choices" };

Dictionary _defaults() {
	Dictionary settings;
	settings["area"] = String(); // The event's preview_scene.
	settings["fps"] = 12;
	Array resolution;
	resolution.push_back(1920);
	resolution.push_back(1080);
	settings["resolution"] = resolution;
	settings["start_command"] = 0;
	settings["end_command"] = -1;
	settings["max_seconds"] = 120.0;
	settings["include_ui"] = true;
	settings["seed"] = 1;
	settings["dialogue_seconds"] = 2.5;
	settings["choices"] = Array();
	return settings;
}

bool _is_number(const Variant &p_value) {
	return p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT;
}

bool _is_whole(const Variant &p_value, int p_min, int p_max) {
	if (!_is_number(p_value)) {
		return false;
	}
	const double value = p_value;
	return value == Math::floor(value) && value >= p_min && value <= p_max;
}

// Messages for values outside their bounds; whole numbers are converted to int.
PackedStringArray _check(Dictionary &r_settings) {
	PackedStringArray errors;
	const auto whole = [&](const char *p_key, int p_min, int p_max) {
		if (_is_whole(r_settings[p_key], p_min, p_max)) {
			r_settings[p_key] = int(r_settings[p_key]);
		} else {
			errors.push_back(vformat("%s is a whole number from %d to %d.", p_key, p_min, p_max));
		}
	};
	const auto number = [&](const char *p_key, double p_min, double p_max) {
		if (!_is_number(r_settings[p_key]) || double(r_settings[p_key]) < p_min || double(r_settings[p_key]) > p_max) {
			errors.push_back(vformat("%s is a number from %s to %s.", p_key, String::num(p_min), String::num(p_max)));
		}
	};
	whole("fps", 10, 60);
	whole("start_command", 0, 1000000);
	whole("end_command", -1, 1000000);
	whole("seed", 0, 2147483647);
	number("max_seconds", 1, 300);
	number("dialogue_seconds", 0.1, 30);
	const Variant resolution = r_settings["resolution"];
	const Array size = resolution.get_type() == Variant::ARRAY ? Array(resolution) : Array();
	if (size.size() != 2 || !_is_whole(size[0], 320, 1920) || !_is_whole(size[1], 180, 1080) || int(size[0]) % 2 || int(size[1]) % 2) {
		errors.push_back("resolution is [width, height]: both even, 320-1920 by 180-1080.");
	} else {
		Array whole_size;
		whole_size.push_back(int(size[0]));
		whole_size.push_back(int(size[1]));
		r_settings["resolution"] = whole_size;
	}
	if (r_settings["include_ui"].get_type() != Variant::BOOL) {
		errors.push_back("include_ui is true or false.");
	}
	if (r_settings["area"].get_type() != Variant::STRING) {
		errors.push_back("area is a scene or map ID, or its res:// path.");
	}
	bool choices_ok = r_settings["choices"].get_type() == Variant::ARRAY;
	if (choices_ok) {
		Array choices;
		for (const Variant &choice : Array(r_settings["choices"])) {
			choices_ok = choices_ok && _is_whole(choice, 0, 1000);
			choices.push_back(choices_ok ? int(choice) : 0);
		}
		r_settings["choices"] = choices;
	}
	if (!choices_ok) {
		errors.push_back("choices is an array of option numbers, from 0.");
	}
	return errors;
}

Dictionary _read_event(const String &p_id) {
	const String path = String("res://events").path_join(p_id + ".json");
	if (p_id.is_empty() || !p_id.is_valid_filename() || !FileAccess::exists(path)) {
		return Dictionary();
	}
	const Variant data = JSON::parse_string(FileAccess::get_file_as_string(path));
	return data.get_type() == Variant::DICTIONARY ? Dictionary(data) : Dictionary();
}

// Unsupported command names and whether the area changes, following common events (seen stops loops).
void _scan(const Array &p_commands, PackedStringArray &r_unsupported, bool &r_changes_area, HashSet<String> &r_seen) {
	for (const Variant &entry : p_commands) {
		if (entry.get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary command = entry;
		const String cmd = command.get("cmd", String());
		for (const char *unsupported : UNSUPPORTED_COMMANDS) {
			if (cmd == unsupported && !r_unsupported.has(cmd)) {
				r_unsupported.push_back(cmd);
			}
		}
		r_changes_area = r_changes_area || cmd == "change_area";
		const String id = command.get("event_id", String());
		if (cmd == "common_event" && !r_seen.has(id)) {
			r_seen.insert(id);
			const Variant commands = _read_event(id).get("commands", Variant());
			if (commands.get_type() == Variant::ARRAY) {
				_scan(commands, r_unsupported, r_changes_area, r_seen);
			}
		}
	}
}

Dictionary _warning(const char *p_code, const String &p_message) {
	Dictionary warning;
	warning["code"] = p_code;
	warning["message"] = p_message;
	return warning;
}

// Free bytes on the drive p_folder will be on.
int64_t _free_space(const String &p_folder) {
	String existing = ProjectSettings::get_singleton()->globalize_path(p_folder);
	while (!DirAccess::dir_exists_absolute(existing) && existing != existing.get_base_dir()) {
		existing = existing.get_base_dir();
	}
	Ref<DirAccess> dir = DirAccess::open(existing);
	return dir.is_valid() ? int64_t(dir->get_space_left()) : 0;
}

// Sandboxes of renders nobody polled to the end. Older than the longest job, so none is in use.
void _sweep_video_sandboxes() {
	const String temp = OS::get_singleton()->get_temp_path();
	const int64_t now = int64_t(OS::get_singleton()->get_unix_time());
	for (const String &name : DirAccess::get_directories_at(temp)) {
		if (name.begins_with(VIDEO_SANDBOX_PREFIX) && now - name.trim_prefix(VIDEO_SANDBOX_PREFIX).get_slice("_", 0).to_int() > 5 * 3600) {
			StudioAI::remove_sandbox(temp.path_join(name));
		}
	}
}

} // namespace

Dictionary StudioAI::get_video_schema() {
	Dictionary schema;
	schema["ok"] = true;
	schema["schema_version"] = SCHEMA_VERSION;
	schema["name"] = "event_render";
	schema["where"] = "The optional \"render\" object of an event file (res://events). render_event_video arguments override it.";
	schema["defaults"] = _defaults();
	Dictionary fields;
	fields["area"] = "3D scene or map ID or res:// path; empty uses the event's preview_scene.";
	fields["fps"] = "10-60.";
	fields["resolution"] = "[width, height], both even, 320-1920 by 180-1080.";
	fields["start_command"] = "Index of the first command whose frames are kept. The event always runs from the start.";
	fields["end_command"] = "Index of the last command kept, or -1 for the end of the event.";
	fields["max_seconds"] = "1-300: the longest video.";
	fields["include_ui"] = "Show the HUD and dialogue boxes.";
	fields["seed"] = "Random seed.";
	fields["dialogue_seconds"] = "0.1-30: how long each dialogue line stays.";
	fields["choices"] = "Option number (from 0) picked at each Show Choices, in order; 0 once they run out.";
	schema["fields"] = fields;
	PackedStringArray unsupported;
	for (const char *cmd : UNSUPPORTED_COMMANDS) {
		unsupported.push_back(cmd);
	}
	schema["unsupported_commands"] = unsupported;
	return schema;
}

Dictionary StudioAI::render_event_video(const Dictionary &p_args) {
	const String event_id = p_args.get("event", String());
	const Dictionary event = _read_event(event_id);
	if (event.is_empty()) {
		return fail("UNKNOWN_EVENT", "Give \"event\", an ID in res://events.");
	}
	if (event.get("commands", Variant()).get_type() != Variant::ARRAY) {
		return fail("INVALID_EVENT", vformat("Event %s has no commands array.", event_id));
	}
	const Array commands = event["commands"];

	Dictionary settings = _defaults();
	Array warnings;
	const Variant block = event.get("render", Dictionary());
	if (block.get_type() != Variant::DICTIONARY) {
		return fail("INVALID_RENDER", "The event's \"render\" is an object.");
	}
	for (const Variant &key : Dictionary(block).keys()) {
		if (!settings.has(key)) {
			warnings.push_back(_warning("UNKNOWN_FIELD", vformat("render.%s isn't used.", String(key))));
		}
	}
	for (const char *key : RENDER_KEYS) {
		if (p_args.has(key)) {
			settings[key] = p_args[key];
		} else if (Dictionary(block).has(key)) {
			settings[key] = Dictionary(block)[key];
		}
	}
	const PackedStringArray errors = _check(settings);
	if (!errors.is_empty()) {
		Dictionary result = fail("INVALID_RENDER", errors[0]);
		result["errors"] = errors;
		return result;
	}

	const String wanted_area = String(settings["area"]).is_empty() ? String(event.get("preview_scene", String())) : String(settings["area"]);
	const String path = resolve_area(wanted_area);
	if (path.is_empty()) {
		return fail("UNKNOWN_AREA", wanted_area.is_empty() ? String("Set render.area, \"area\" or the event's Preview Scene.") : vformat("No scene or map \"%s\".", wanted_area));
	}
	const Variant area_data = JSON::parse_string(FileAccess::get_file_as_string(path));
	if (area_data.get_type() != Variant::DICTIONARY || !StudioScene3D::is_3d(area_data)) {
		return fail("NOT_3D", vformat("%s isn't a 3D area.", path));
	}
	const int start = settings["start_command"];
	const int end = settings["end_command"];
	if (start >= commands.size() || end >= commands.size() || (end >= 0 && end < start)) {
		return fail("BAD_RANGE", vformat("The event has commands 0 to %d; end_command is -1 or at least start_command.", commands.size() - 1));
	}

	PackedStringArray unsupported;
	bool changes_area = false;
	HashSet<String> seen;
	seen.insert(event_id);
	_scan(commands, unsupported, changes_area, seen);
	if (!unsupported.is_empty()) {
		Dictionary result = fail("UNSUPPORTED_COMMAND", vformat("These can't be rendered: %s.", String(", ").join(unsupported)));
		result["commands"] = unsupported;
		return result;
	}
	if (changes_area) {
		warnings.push_back(_warning("CHANGE_AREA", "The area entered by Change Area keeps its triggers, which can start events of their own."));
	}

	const String output_dir = String(p_args.get("output_dir", String())).is_empty() ? String(VIDEO_DIR).path_join(event_id) : String(p_args["output_dir"]).simplify_path();
	const String localized = ProjectSettings::get_singleton()->localize_path(output_dir);
	if (!output_dir.is_absolute_path() || output_dir.contains("..") || output_dir.begins_with("user://") || (localized.begins_with("res://") && !localized.begins_with("res://.tmp/"))) {
		return fail("BAD_ARGUMENTS", "output_dir must be under res://.tmp/ or an absolute folder outside the project.");
	}

	const Array size = settings["resolution"];
	const int fps = settings["fps"];
	const int max_frames = int(Math::ceil(double(settings["max_seconds"]) * fps));
	const int64_t estimate = int64_t(max_frames * double(int(size[0])) * int(size[1]) * 3.0 * PNG_RATIO);
	const int64_t required = int64_t(estimate * 1.2) + RESERVE_BYTES;
	const int64_t available = _free_space(output_dir);
	Dictionary plan;
	plan["event"] = event_id;
	plan["area"] = path;
	plan["settings"] = settings;
	plan["output_dir"] = output_dir;
	plan["max_frames"] = max_frames;
	plan["estimate_bytes"] = estimate;
	plan["required_bytes"] = required;
	plan["free_bytes"] = available;
	plan["warnings"] = warnings;
	if (available < required) {
		Dictionary result = fail("INSUFFICIENT_DISK", vformat("The render may need %s; %s has %s free. Lower max_seconds or resolution, or give output_dir on another drive.",
				String::humanize_size(required), output_dir, String::humanize_size(available)));
		result.merge(plan);
		return result;
	}

	if (!FileAccess::exists(VIDEO_SCRIPT)) {
		return fail("NO_VIDEO_SCRIPT", vformat("%s is missing from the project.", VIDEO_SCRIPT));
	}
	Dictionary check;
	check["target"] = path;
	check["verify_checksums"] = true;
	const PackedStringArray problems = validate_area(check, String()).get("asset_problems", PackedStringArray());
	if (!problems.is_empty()) {
		Dictionary result = fail("STALE_ASSETS", vformat("%d referenced asset(s) are missing, unimported or stale; run import_assets.", problems.size()));
		result["files"] = problems;
		return result;
	}
	if (bool(p_args.get("dry_run", false))) {
		plan["ok"] = true;
		plan["dry_run"] = true;
		return plan;
	}

	// One render at a time, also across editor restarts.
	if (FileAccess::exists(LOCK_PATH)) {
		const Variant lock = JSON::parse_string(FileAccess::get_file_as_string(LOCK_PATH));
		if (lock.get_type() == Variant::DICTIONARY) {
			Dictionary query;
			query["job_id"] = Dictionary(lock).get("job_id", String());
			const Dictionary held = get_job_status(query);
			const String state = held.get("state", String());
			if (bool(held.get("ok", false)) && state != "done" && state != "failed" && state != "cancelled") {
				return fail("BUSY", vformat("Video job %s is still running.", String(query["job_id"])));
			}
		}
		DirAccess::remove_absolute(LOCK_PATH);
	}
	DirAccess::make_dir_recursive_absolute(VIDEO_DIR);
	const String ignore = "res://.tmp/.gdignore";
	if (!FileAccess::exists(ignore)) {
		FileAccess::open(ignore, FileAccess::WRITE);
	}

	_sweep_video_sandboxes();
	// The game gets its own user:// folder, so a render can't read or write the player's saves.
	const String sandbox = OS::get_singleton()->get_temp_path().path_join(vformat("%s%d_%d", VIDEO_SANDBOX_PREFIX, int64_t(OS::get_singleton()->get_unix_time()), int64_t(OS::get_singleton()->get_ticks_usec() % 1000000)));
	if (DirAccess::make_dir_recursive_absolute(sandbox) != OK) {
		return fail("WRITE_FAILED", vformat("Can't create %s.", sandbox));
	}

	Dictionary request = settings.duplicate(true);
	request["event"] = event_id;
	request["area"] = path;
	request["commands"] = commands;
	request["output_dir"] = output_dir;
	request["sandbox"] = sandbox;
	request["lock_path"] = LOCK_PATH;
	request["timeout_sec"] = CLAMP(600 + max_frames * 3, 600, 14400);
	Vector<String> engine_args;
	engine_args.push_back("--fixed-fps"); // Every frame is exactly 1/fps s, however long it took.
	engine_args.push_back(itos(fps));
	engine_args.push_back("--audio-driver");
	engine_args.push_back("Dummy");
	Dictionary result = start_job("vid", VIDEO_SCRIPT, request, engine_args);
	if (!bool(result.get("ok", false))) {
		return result;
	}
	Dictionary lock;
	lock["job_id"] = result["job_id"];
	Ref<FileAccess> file = FileAccess::open(LOCK_PATH, FileAccess::WRITE);
	if (file.is_valid()) {
		file->store_string(JSON::stringify(lock));
	}
	result["max_frames"] = max_frames;
	result["estimate_bytes"] = estimate;
	result["warnings"] = warnings;
	return result;
}
