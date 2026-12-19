/**************************************************************************/
/*  studio_ai_render.cpp                                                  */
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
#include "core/os/os.h"
#include "core/os/process_id.h"
#include "core/templates/hash_map.h"
#include "editor/plugins/studio_scene3d_builder.h"

// Render jobs. The capture itself is runtime/tools/ai/render_area.gd, run in a separate windowed process so it
// uses the project's real renderer. This side checks the request and the assets, starts the process and reads
// its status file.

namespace {

constexpr const char *REVIEW_DIR = "res://.tmp/review";
constexpr const char *JOB_DIR = "res://.tmp/review/jobs";
constexpr const char *RENDER_SCRIPT = "res://runtime/tools/ai/render_area.gd";
constexpr int DEFAULT_TIMEOUT = 300;

HashMap<String, ProcessID> processes; // Jobs this process started.
String last_job;
int render_count = 0;

bool _write_json(const String &p_path, const Dictionary &p_data) {
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	if (file.is_null()) {
		return false;
	}
	file->store_string(JSON::stringify(p_data, "\t", false) + "\n");
	return true;
}

Dictionary _read_json(const String &p_path) {
	if (!FileAccess::exists(p_path)) {
		return Dictionary();
	}
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(FileAccess::get_file_as_string(p_path)) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		return Dictionary();
	}
	return json->get_data();
}

bool _is_final(const String &p_state) {
	return p_state == "done" || p_state == "failed" || p_state == "cancelled";
}

} // namespace

String StudioAI::resolve_area(const String &p_area) {
	if (p_area.begins_with("res://")) {
		const String path = p_area.simplify_path();
		return (path.begins_with("res://scenes/") || path.begins_with("res://maps/")) && FileAccess::exists(path) ? path : String();
	}
	if (p_area.is_empty() || !p_area.is_valid_filename()) {
		return String();
	}
	const char *folders[] = { "res://scenes", "res://maps" };
	for (const char *folder : folders) {
		const String path = String(folder).path_join(p_area + ".json");
		if (FileAccess::exists(path)) {
			return path;
		}
	}
	return String();
}

Dictionary StudioAI::fail(const String &p_code, const String &p_message) {
	Dictionary result;
	result["ok"] = false;
	result["code"] = p_code;
	result["error"] = p_message;
	return result;
}

Dictionary StudioAI::start_job(const String &p_prefix, const String &p_script, const Dictionary &p_request, const Vector<String> &p_engine_args) {
	const String sandbox = p_request.get("sandbox", String());
	if (!last_job.is_empty()) {
		Dictionary query;
		query["job_id"] = last_job;
		const Dictionary previous = get_job_status(query);
		if (bool(previous.get("ok", false)) && !_is_final(previous.get("state", String()))) {
			remove_sandbox(sandbox);
			return fail("BUSY", vformat("Job %s is still running.", last_job));
		}
	}

	const int64_t now = int64_t(OS::get_singleton()->get_unix_time());
	const String job_id = vformat("%s_%d_%d_%d", p_prefix, now, int64_t(OS::get_singleton()->get_ticks_usec() % 1000000), ++render_count);
	// A video may take hours; everything else stays within 30 minutes.
	const int timeout = CLAMP(int(p_request.get("timeout_sec", DEFAULT_TIMEOUT)), 30, p_prefix == "vid" ? 14400 : 1800);
	Dictionary request = p_request.duplicate(true);
	request["job_id"] = job_id;
	request["timeout_sec"] = timeout;
	request["status_path"] = String(JOB_DIR).path_join(job_id + ".status.json");
	request["cancel_path"] = String(JOB_DIR).path_join(job_id + ".cancel");
	request["created"] = now;

	DirAccess::make_dir_recursive_absolute(JOB_DIR);
	const String ignore = String(REVIEW_DIR).path_join(".gdignore");
	if (!FileAccess::exists(ignore)) {
		FileAccess::open(ignore, FileAccess::WRITE);
	}
	Dictionary status;
	status["job_id"] = job_id;
	status["kind"] = p_prefix == "vid" ? "video" : (p_prefix == "prv" ? "preview" : "render");
	status["state"] = "queued";
	status["created"] = now;
	status["timeout_sec"] = timeout;
	const String request_path = String(JOB_DIR).path_join(job_id + ".json");
	if (!_write_json(request_path, request) || !_write_json(request["status_path"], status)) {
		return fail("WRITE_FAILED", vformat("Can't write under %s.", JOB_DIR));
	}

	List<String> args;
	args.push_back("--path");
	args.push_back(ProjectSettings::get_singleton()->globalize_path("res://"));
	const char *options[] = { "rendering_method", "rendering_driver" };
	for (const char *option : options) {
		const String value = p_request.get(option, String());
		if (!value.is_empty()) {
			args.push_back("--" + String(option).replace_char('_', '-'));
			args.push_back(value);
		}
	}
	args.push_back("--position"); // Off-screen: it must draw, so it can't be headless or minimized.
	args.push_back("-2400,-2400");
	args.push_back("--resolution");
	args.push_back("320x180");
	for (const String &arg : p_engine_args) {
		args.push_back(arg);
	}
	args.push_back("-s");
	args.push_back(p_script);
	args.push_back("--");
	args.push_back("--job=" + request_path);
	// The child reads where user:// is from these when it starts; ours are put back right after.
	const char *data_variables[] = { "APPDATA", "LOCALAPPDATA", "XDG_DATA_HOME" };
	String old_values[3];
	bool had[3] = {};
	if (!sandbox.is_empty()) {
		args.push_back("--sandbox=" + sandbox);
		for (int i = 0; i < 3; i++) {
			had[i] = OS::get_singleton()->has_environment(data_variables[i]);
			old_values[i] = OS::get_singleton()->get_environment(data_variables[i]);
			OS::get_singleton()->set_environment(data_variables[i], sandbox);
		}
	}
	ProcessID pid = 0;
	const Error error = OS::get_singleton()->create_process(OS::get_singleton()->get_executable_path(), args, &pid);
	if (!sandbox.is_empty()) {
		for (int i = 0; i < 3; i++) {
			if (had[i]) {
				OS::get_singleton()->set_environment(data_variables[i], old_values[i]);
			} else {
				OS::get_singleton()->unset_environment(data_variables[i]);
			}
		}
	}
	if (error != OK) {
		return fail("SPAWN_FAILED", vformat("Couldn't start the render process (error %d).", int(error)));
	}
	processes[job_id] = pid;
	last_job = job_id;

	Dictionary result;
	result["ok"] = true;
	result["job_id"] = job_id;
	result["state"] = "queued";
	result["output_dir"] = p_request.get("output_dir", String());
	return result;
}

Dictionary StudioAI::render(const Dictionary &p_args, bool p_single) {
	const String path = resolve_area(p_args.get("area", String()));
	if (path.is_empty()) {
		return fail("UNKNOWN_AREA", "\"area\" must be a scene or map ID, or its res:// path.");
	}
	if (!StudioScene3D::is_3d(_read_json(path))) {
		return fail("NOT_3D", vformat("%s isn't a 3D area.", path));
	}
	if (bool(p_args.get("include_ui", false))) {
		return fail("UNSUPPORTED", "include_ui: dialogue and HUD exist only in the running game.");
	}
	if (!String(p_args.get("marker_id", String())).is_empty() && p_args.has("camera")) {
		return fail("BAD_ARGUMENTS", "Give marker_id or camera, not both.");
	}
	if (!FileAccess::exists(RENDER_SCRIPT)) {
		return fail("NO_RENDERER_SCRIPT", vformat("%s is missing from the project.", RENDER_SCRIPT));
	}
	const String area_id = path.get_file().get_basename();
	const String output_dir = String(p_args.get("output_dir", String(REVIEW_DIR).path_join(area_id))).simplify_path();
	// Inside the project, only under .tmp: a capture folder gets a .gdignore.
	if (output_dir.contains("..") || (output_dir.begins_with("res://") && !output_dir.begins_with("res://.tmp/"))) {
		return fail("BAD_ARGUMENTS", "output_dir must be under res://.tmp/, user:// or an absolute folder.");
	}
	// A stale or unimported texture would render as if nothing were wrong.
	Dictionary check;
	check["target"] = path;
	check["verify_checksums"] = true;
	const Dictionary validation = validate_area(check, String());
	const PackedStringArray problems = validation.get("asset_problems", PackedStringArray());
	if (!problems.is_empty()) {
		Dictionary result = fail("STALE_ASSETS", vformat("%d referenced asset(s) are missing, unimported or stale; run import_assets.", problems.size()));
		result["files"] = problems;
		return result;
	}

	Dictionary request = p_args.duplicate(true);
	request["area"] = path;
	request["output_dir"] = output_dir;
	request["single"] = p_single;
	return start_job("ren", RENDER_SCRIPT, request, Vector<String>());
}

Dictionary StudioAI::get_job_status(const Dictionary &p_args) {
	const String job_id = p_args.get("job_id", String());
	if (job_id.begins_with("imp_")) {
		const Dictionary job = get_import_job(job_id);
		return job.is_empty() ? fail("UNKNOWN_JOB", "No such import job in this process.") : job;
	}
	const bool video = job_id.begins_with("vid_");
	if (!(job_id.begins_with("ren_") || job_id.begins_with("prv_") || video) || !job_id.is_valid_filename()) {
		return fail("UNKNOWN_JOB", "\"job_id\" isn't a job ID.");
	}
	const String status_path = String(JOB_DIR).path_join(job_id + ".status.json");
	// The process replaces the status file as it goes, so for a moment there may be none; the request file
	// is written once and stays.
	if (!FileAccess::exists(status_path) && !FileAccess::exists(String(JOB_DIR).path_join(job_id + ".json"))) {
		return fail("UNKNOWN_JOB", vformat("No job %s.", job_id));
	}
	// Checked before reading: a process that has exited has written its last status.
	const bool exited = processes.has(job_id) && !OS::get_singleton()->is_process_running(processes[job_id]);
	Dictionary status = _read_json(status_path);
	const bool unreadable = status.is_empty(); // Caught while being replaced.
	if (unreadable) {
		status["job_id"] = job_id;
		status["state"] = "running";
	}
	if (!_is_final(status.get("state", String()))) {
		const int64_t age = int64_t(OS::get_singleton()->get_unix_time()) - int64_t(status.get("created", 0));
		// Without a status there is no age to go by; a process that has exited won't write one any more.
		if (exited || (!unreadable && age > int64_t(status.get("timeout_sec", DEFAULT_TIMEOUT)) + 30)) {
			status["state"] = "failed";
			Dictionary error;
			error["code"] = exited ? "PROCESS_EXITED" : "TIMEOUT";
			error["message"] = "The render process stopped without a result.";
			status["error"] = error;
		}
	}
	// A video reports as it goes: silence means it hangs, or died with an earlier editor.
	if (video && !unreadable && !_is_final(status.get("state", String()))) {
		const int64_t now = int64_t(OS::get_singleton()->get_unix_time());
		const bool silent = status.has("updated") ? now - int64_t(status["updated"]) > 180 : now - int64_t(status.get("created", 0)) > 300;
		if (silent) {
			FileAccess::open(String(JOB_DIR).path_join(job_id + ".cancel"), FileAccess::WRITE);
			status["state"] = "failed";
			Dictionary error;
			error["code"] = "STALLED";
			error["message"] = "The render stopped reporting progress.";
			status["error"] = error;
		}
	}
	status["ok"] = true;
	if ((job_id.begins_with("prv_") || video) && _is_final(status.get("state", String()))) {
		// Its log file is open until it has quit.
		for (int i = 0; i < 100 && processes.has(job_id) && OS::get_singleton()->is_process_running(processes[job_id]); i++) {
			OS::get_singleton()->delay_usec(50000);
		}
		const Dictionary request = _read_json(String(JOB_DIR).path_join(job_id + ".json"));
		remove_sandbox(request.get("sandbox", String()));
		// A process that died couldn't drop its own lock.
		const String lock = request.get("lock_path", String());
		if (!lock.is_empty() && String(_read_json(lock).get("job_id", String())) == job_id) {
			DirAccess::remove_absolute(lock);
		}
	}
	return status;
}

Dictionary StudioAI::cancel_job(const Dictionary &p_args) {
	const String job_id = p_args.get("job_id", String());
	if (job_id.begins_with("imp_")) {
		const Dictionary job = cancel_import_job(job_id);
		return job.is_empty() ? fail("UNKNOWN_JOB", "No such import job in this process.") : job;
	}
	const Dictionary status = get_job_status(p_args);
	if (bool(status.get("ok", false)) && !_is_final(status.get("state", String()))) {
		// The render process watches for this file; no process is killed by a stored PID.
		FileAccess::open(String(JOB_DIR).path_join(job_id + ".cancel"), FileAccess::WRITE);
	}
	return status;
}
