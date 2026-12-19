/**************************************************************************/
/*  studio_ai_import.cpp                                                  */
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
#include "core/error/error_macros.h"
#include "core/io/config_file.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/templates/hash_map.h"
#include "editor/file_system/editor_file_system.h"
#include "scene/main/scene_tree.h"

// Targeted import: only the listed files (and what a .gltf / .glb points to) are imported.
//
// In the editor, EditorFileSystem::reimport_files() runs for one file per tick, so the job's status can be read
// between files; one file's import still blocks the editor while it runs. Without the editor there is no
// EditorFileSystem, so a stale file's imported outputs are deleted and Godot's --import is run: that rescans
// the whole project, though it imports only what changed.

namespace {

const char *IMPORTABLE[] = { "png", "jpg", "jpeg", "webp", "svg", "tga", "bmp", "exr", "hdr", "glb", "gltf" };

HashMap<String, Dictionary> jobs;
Vector<String> queue;
bool scheduled = false;
bool stepping = false;
int job_count = 0;

bool _importable(const String &p_path) {
	const String extension = p_path.get_extension().to_lower();
	for (const char *item : IMPORTABLE) {
		if (extension == item) {
			return true;
		}
	}
	return false;
}

// Why p_path can't be imported, or "".
String _refusal(const String &p_path) {
	if (!p_path.begins_with("res://") || p_path.contains("..") || p_path.begins_with("res://.")) {
		return "Not a project source path.";
	}
	if (!FileAccess::exists(p_path)) {
		return "The file doesn't exist.";
	}
	for (String dir = p_path.get_base_dir(); dir != "res://" && !dir.is_empty(); dir = dir.get_base_dir()) {
		if (FileAccess::exists(dir.path_join(".gdignore"))) {
			return "The file is in a folder with .gdignore, which is never imported.";
		}
	}
	return String();
}

Dictionary _file_entry(const String &p_path, const String &p_error = String()) {
	Dictionary entry;
	entry["path"] = p_path;
	entry["status"] = p_error.is_empty() ? "pending" : "failed";
	Array errors;
	if (!p_error.is_empty()) {
		errors.push_back(p_error);
	}
	entry["errors"] = errors;
	return entry;
}

void _finish_file(Dictionary p_entry, const String &p_action) {
	const String path = p_entry["path"];
	const String status = StudioAI::import_status(path, true);
	p_entry["import"] = status;
	p_entry["action"] = p_action;
	p_entry["status"] = status == "ok" ? "ok" : "failed";
	PackedStringArray changed;
	changed.push_back(path);
	StudioAI::invalidate_paths(changed);
}

void _finish_job(Dictionary p_job) {
	bool failed = false;
	const Array files = Dictionary(p_job["result"])["files"];
	for (int i = 0; i < files.size(); i++) {
		failed = failed || String(Dictionary(files[i])["status"]) != "ok";
	}
	p_job["state"] = failed ? "failed" : "done";
}

void _collect_error(void *p_errors, const char *, const char *, int, const char *p_error, const char *p_explanation, bool, ErrorHandlerType p_type) {
	if (p_type != ERR_HANDLER_WARNING && Thread::is_main_thread()) {
		Array *errors = static_cast<Array *>(p_errors);
		errors->push_back(String::utf8(p_explanation && p_explanation[0] ? p_explanation : p_error));
	}
}

void _import_step();

void _schedule() {
	SceneTree *tree = SceneTree::get_singleton();
	if (!scheduled && !stepping && tree && !queue.is_empty()) {
		scheduled = true;
		tree->create_timer(0.05)->connect("timeout", callable_mp_static(&_import_step));
	}
}

void _import_step() {
	scheduled = false;
	EditorFileSystem *efs = EditorFileSystem::get_singleton();
	if (queue.is_empty() || !efs) {
		return;
	}
	if (efs->is_scanning() || efs->is_importing()) {
		_schedule();
		return;
	}
	Dictionary job = jobs[queue[0]];
	Array files = Dictionary(job["result"])["files"];
	Dictionary progress = job["progress"];
	int index = progress["done"];
	if (index < files.size() && String(job["state"]) != "cancelled") {
		job["state"] = "running";
		Dictionary entry = files[index];
		if (String(entry["status"]) == "pending") {
			const String path = entry["path"];
			const bool reimport = _importable(path) && (bool(job["force"]) || StudioAI::import_status(path, true) != "ok");
			Array errors = entry["errors"];
			ErrorHandlerList handler;
			handler.errfunc = _collect_error;
			handler.userdata = &errors;
			stepping = true; // A reimport can run the main loop.
			add_error_handler(&handler);
			if (!reimport || efs->get_filesystem_path(path.get_base_dir()) == nullptr || efs->find_file(path, nullptr) == nullptr) {
				efs->update_file(path); // Makes a new file (or folder) known without a scan.
			}
			if (reimport) {
				Vector<String> one;
				one.push_back(path);
				efs->reimport_files(one);
			}
			remove_error_handler(&handler);
			stepping = false;
			_finish_file(entry, reimport ? "reimported" : "up_to_date");
		}
		progress["done"] = ++index;
	}
	if (index >= files.size() || String(job["state"]) == "cancelled") {
		if (String(job["state"]) != "cancelled") {
			_finish_job(job);
		}
		queue.remove_at(0);
	}
	_schedule();
}

// Without the editor: delete what is stale, then let "--import" rebuild it. Returns whether it ran.
bool _import_without_editor(Array p_files, bool p_force, String &r_output) {
	Vector<int> stale;
	for (int i = 0; i < p_files.size(); i++) {
		const Dictionary entry = p_files[i];
		const String path = entry["path"];
		if (String(entry["status"]) != "pending" || !_importable(path) || (!p_force && StudioAI::import_status(path, true) == "ok")) {
			continue;
		}
		stale.push_back(i);
		// A file replaced with the same modified time is only reimported if its outputs are gone.
		Ref<ConfigFile> config;
		config.instantiate();
		if (FileAccess::exists(path + ".import") && config->load(path + ".import") == OK) {
			const Array outputs = config->get_value("deps", "dest_files", Array());
			for (const Variant &output : outputs) {
				if (String(output).begins_with("res://.godot/imported/")) {
					DirAccess::remove_absolute(output);
				}
			}
		}
		DirAccess::remove_absolute("res://.godot/imported/" + path.get_file() + "-" + path.md5_text() + ".md5");
	}
	if (stale.is_empty()) {
		return false;
	}
	List<String> args;
	args.push_back("--headless");
	args.push_back("--path");
	args.push_back(ProjectSettings::get_singleton()->globalize_path("res://"));
	args.push_back("--import");
	int code = 0;
	const Error error = OS::get_singleton()->execute(OS::get_singleton()->get_executable_path(), args, &r_output, &code, true);
	if (error != OK) {
		r_output = vformat("ERROR: couldn't run --import (error %d).", int(error));
	}
	return true;
}

} // namespace

Dictionary StudioAI::import_assets(const Dictionary &p_args) {
	const Variant paths_value = p_args.get("paths", Variant());
	const Array paths = paths_value.get_type() == Variant::ARRAY || paths_value.get_type() == Variant::PACKED_STRING_ARRAY ? Array(paths_value) : Array();
	if (paths.is_empty()) {
		Dictionary result;
		result["ok"] = false;
		result["code"] = "BAD_ARGUMENTS";
		result["error"] = "\"paths\" is required: an array of res:// files.";
		return result;
	}

	Array files;
	PackedStringArray listed;
	for (const Variant &value : paths) {
		const String path = String(value).simplify_path();
		const String refusal = _refusal(path);
		if (refusal.is_empty() && (path.get_extension().to_lower() == "glb" || path.get_extension().to_lower() == "gltf")) {
			for (const String &dependency : gltf_dependencies(path)) {
				if (_importable(dependency) && !listed.has(dependency)) {
					listed.push_back(dependency); // Before the model that uses it.
					files.push_back(_file_entry(dependency, _refusal(dependency)));
				}
			}
		}
		if (!listed.has(path)) {
			listed.push_back(path);
			files.push_back(_file_entry(path, refusal));
		}
	}

	const String job_id = vformat("imp_%d_%d", int64_t(OS::get_singleton()->get_unix_time()), ++job_count);
	Dictionary progress;
	progress["done"] = 0;
	progress["total"] = files.size();
	Dictionary result;
	result["files"] = files;
	Dictionary job;
	job["job_id"] = job_id;
	job["kind"] = "import";
	job["state"] = "queued";
	job["force"] = bool(p_args.get("force", false));
	job["progress"] = progress;
	job["result"] = result;
	jobs[job_id] = job;

	if (EditorFileSystem::get_singleton() && SceneTree::get_singleton()) {
		queue.push_back(job_id);
		_schedule();
	} else {
		String output;
		result["full_scan"] = _import_without_editor(files, job["force"], output);
		const PackedStringArray lines = output.split("\n");
		for (int i = 0; i < files.size(); i++) {
			Dictionary entry = files[i];
			if (String(entry["status"]) != "pending") {
				continue;
			}
			Array errors = entry["errors"];
			for (const String &line : lines) {
				if (line.contains("ERROR") && line.contains(String(entry["path"]).get_file())) {
					errors.push_back(line.strip_edges());
				}
			}
			_finish_file(entry, bool(result["full_scan"]) ? "imported" : "up_to_date");
		}
		progress["done"] = files.size();
		_finish_job(job);
	}
	return get_import_job(job_id);
}

Dictionary StudioAI::get_import_job(const String &p_job_id) {
	if (!jobs.has(p_job_id)) {
		return Dictionary();
	}
	Dictionary result = jobs[p_job_id].duplicate(true);
	result["ok"] = true;
	result.erase("force");
	return result;
}

Dictionary StudioAI::cancel_import_job(const String &p_job_id) {
	if (!jobs.has(p_job_id)) {
		return Dictionary();
	}
	Dictionary job = jobs[p_job_id];
	const String state = job["state"];
	if (state == "queued" || state == "running") {
		job["state"] = "cancelled"; // The next step drops it; a file already importing finishes.
	}
	return get_import_job(p_job_id);
}

void StudioAI::clear_import_jobs() {
	jobs.clear();
	queue.clear();
}
