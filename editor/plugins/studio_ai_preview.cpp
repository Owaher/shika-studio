/**************************************************************************/
/*  studio_ai_preview.cpp                                               */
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

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/os/os.h"
#include "editor/plugins/studio_editor_plugin.h"
#include "editor/plugins/studio_event_previewer.h"
#include "editor/plugins/studio_scene3d_builder.h"

// preview_event. backend "game" runs runtime/tools/ai/preview_run.gd: the real game runner in an off-screen
// window, so what it captures is what Play does. backend "studio" drives the Studio's Event Previewer in the
// editor process and returns a trace only, to compare the two. parity_gaps names the commands of the event
// that the previewer skips or simplifies.

namespace {

constexpr const char *PREVIEW_SCRIPT = "res://runtime/tools/ai/preview_run.gd";
constexpr const char *SANDBOX_PREFIX = "studio_ai_preview_";
constexpr int DEFAULT_FRAMES = 1800;
constexpr int MAX_FRAMES = 36000;
constexpr int MAX_TRACE = 500;
constexpr double STEP = 1.0 / 60.0;

Array _gaps(const Array &p_commands) {
	Array gaps;
	for (int i = 0; i < p_commands.size(); i++) {
		if (p_commands[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const String cmd = Dictionary(p_commands[i]).get("cmd", String());
		String reason;
		if (cmd == "if" || cmd == "choice" || cmd == "random_branch") {
			reason = "The Event Previewer always takes the first branch; the game decides.";
		} else if (cmd == "set_speed") {
			reason = "The Event Previewer only logs this command.";
		} else if (!StudioEventPreviewer::is_previewed_command(cmd)) {
			reason = "The Event Previewer skips this command.";
		}
		if (!reason.is_empty()) {
			Dictionary gap;
			gap["index"] = i;
			gap["command"] = cmd;
			gap["reason"] = reason;
			gaps.push_back(gap);
		}
	}
	return gaps;
}

// Sandboxes of earlier previews that nobody polled to the end. Only folders this tool named are removed.
void _sweep_sandboxes() {
	const String temp = OS::get_singleton()->get_temp_path();
	const int64_t now = int64_t(OS::get_singleton()->get_unix_time());
	for (const String &name : DirAccess::get_directories_at(temp)) {
		if (name.begins_with(SANDBOX_PREFIX) && now - name.trim_prefix(SANDBOX_PREFIX).get_slice("_", 0).to_int() > 3600) {
			StudioAI::remove_sandbox(temp.path_join(name));
		}
	}
}

} // namespace

void StudioAI::remove_sandbox(const String &p_path) {
	// "studio_vid_" is a video render's (studio_ai_video.cpp); the sweep above never matches it.
	if (!p_path.get_file().begins_with(SANDBOX_PREFIX) && !p_path.get_file().begins_with("studio_vid_")) {
		return;
	}
	Ref<DirAccess> dir = DirAccess::open(p_path);
	if (dir.is_null()) {
		return;
	}
	dir->erase_contents_recursive();
	dir.unref();
	DirAccess::remove_absolute(p_path);
}

Dictionary StudioAI::preview_event(const Dictionary &p_args) {
	const String path = resolve_area(p_args.get("area", String()));
	if (path.is_empty()) {
		return fail("UNKNOWN_AREA", "\"area\" must be a scene or map ID, or its res:// path.");
	}
	Array commands;
	const String event_id = p_args.get("event", String());
	if (p_args.get("commands", Variant()).get_type() == Variant::ARRAY) {
		commands = p_args["commands"];
	} else {
		const String event_path = String("res://events").path_join(event_id + ".json");
		if (event_id.is_empty() || !event_id.is_valid_filename() || !FileAccess::exists(event_path)) {
			return fail("UNKNOWN_EVENT", "Give \"event\" (an ID in res://events) or \"commands\".");
		}
		const Variant data = JSON::parse_string(FileAccess::get_file_as_string(event_path));
		if (data.get_type() != Variant::DICTIONARY || Dictionary(data).get("commands", Variant()).get_type() != Variant::ARRAY) {
			return fail("INVALID_EVENT", vformat("%s has no commands array.", event_path));
		}
		commands = Dictionary(data)["commands"];
	}
	const int max_frames = CLAMP(int(p_args.get("max_frames", DEFAULT_FRAMES)), 1, MAX_FRAMES);
	const String backend = p_args.get("backend", "game");

	if (backend == "studio") {
		StudioEditorPlugin *studio = StudioEditorPlugin::get_singleton();
		if (!studio) {
			return fail("EDITOR_REQUIRED", "backend \"studio\" drives the Event Previewer, so it needs the open editor.");
		}
		StudioEventPreviewer *previewer = memnew(StudioEventPreviewer);
		previewer->set_visible(false);
		studio->add_child(previewer);
		if (!previewer->automation_start(path.get_file().get_basename(), commands)) {
			previewer->queue_free();
			return fail("NOT_3D", vformat("%s isn't a 3D area the previewer can build.", path));
		}
		const PackedStringArray ids = p_args.get("inspect_ids", PackedStringArray());
		const double dialogue_seconds = MAX(int(p_args.get("dialogue_frames", 30)), 1) * STEP;
		Array trace;
		int last_index = -2;
		int frame = 0;
		for (; frame < max_frames; frame++) {
			Dictionary state = previewer->automation_state(ids);
			if (int(state["command_index"]) != last_index && trace.size() < MAX_TRACE) {
				last_index = state["command_index"];
				state["frame"] = frame;
				trace.push_back(state);
			}
			if (previewer->automation_finished()) {
				break;
			}
			previewer->automation_step(STEP, dialogue_seconds);
		}
		Dictionary end = previewer->automation_state(ids);
		end["frame"] = frame;
		trace.push_back(end);
		Dictionary run;
		run["trace"] = trace;
		run["finished"] = previewer->automation_finished();
		run["log"] = previewer->get_automation_log();
		run["parity_gaps"] = _gaps(commands);
		previewer->queue_free();
		Dictionary result;
		result["ok"] = true;
		result["state"] = "done";
		result["backend"] = backend;
		result["result"] = run;
		return result;
	}
	if (backend != "game") {
		return fail("BAD_ARGUMENTS", "backend is \"game\" or \"studio\".");
	}

	if (!FileAccess::exists(PREVIEW_SCRIPT)) {
		return fail("NO_PREVIEW_SCRIPT", vformat("%s is missing from the project.", PREVIEW_SCRIPT));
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

	Dictionary request = p_args.duplicate(true);
	request["area"] = path;
	request["commands"] = commands;
	request["max_frames"] = max_frames;
	request["parity_gaps"] = _gaps(commands);
	const String output_dir = String(p_args.get("output_dir", String("res://.tmp/review").path_join(path.get_file().get_basename()).path_join("preview"))).simplify_path();
	if (output_dir.contains("..") || (output_dir.begins_with("res://") && !output_dir.begins_with("res://.tmp/"))) {
		return fail("BAD_ARGUMENTS", "output_dir must be under res://.tmp/, user:// or an absolute folder.");
	}
	request["output_dir"] = output_dir;

	_sweep_sandboxes();
	// The game gets its own user:// folder, so a preview can't read or write the player's saves.
	const String sandbox = OS::get_singleton()->get_temp_path().path_join(vformat("%s%d_%d", SANDBOX_PREFIX, int64_t(OS::get_singleton()->get_unix_time()), int64_t(OS::get_singleton()->get_ticks_usec() % 1000000)));
	if (DirAccess::make_dir_recursive_absolute(sandbox) != OK) {
		return fail("WRITE_FAILED", vformat("Can't create %s.", sandbox));
	}
	request["sandbox"] = sandbox;
	Vector<String> engine_args;
	engine_args.push_back("--fixed-fps"); // Every frame is exactly 1/60 s, however long it took.
	engine_args.push_back("60");
	return start_job("prv", PREVIEW_SCRIPT, request, engine_args);
}
