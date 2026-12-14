/**************************************************************************/
/*  studio_kimya_deliver_page.cpp                                         */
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

#include "studio_kimya_deliver_page.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/plugins/studio_kimya_project.h"
#include "editor/plugins/studio_kimya_timeline.h"
#include "editor/themes/editor_scale.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/light_3d.h"
#include "scene/3d/node_3d.h"
#include "scene/3d/world_environment.h"
#include "scene/gui/button.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/label.h"
#include "scene/gui/option_button.h"
#include "scene/gui/progress_bar.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/separator.h"
#include "scene/gui/split_container.h"
#include "scene/gui/tree.h"
#include "scene/main/viewport.h"
#include "scene/resources/environment.h"

// ---------------------------------------------------------------------------------------------
// Helpers.

static String _clock(double p_seconds) {
	const int total = int(Math::round(MAX(p_seconds, 0.0)));
	return vformat("%d:%02d", total / 60, total % 60);
}

static String _size_text(uint64_t p_bytes) {
	if (p_bytes >= 1024 * 1024) {
		return String::num(double(p_bytes) / (1024.0 * 1024.0), 1) + " MB";
	}
	return String::num(double(p_bytes) / 1024.0, 0) + " KB";
}

static uint64_t _file_size(const String &p_path) {
	const Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ);
	return file.is_valid() ? file->get_length() : 0;
}

// Deletes p_dir's files and then p_dir (it holds no folders).
static void _remove_folder(const String &p_dir) {
	if (!DirAccess::dir_exists_absolute(p_dir)) {
		return;
	}
	Ref<DirAccess> dir = DirAccess::open(p_dir);
	if (dir.is_null()) {
		return;
	}
	dir->set_include_hidden(true); // .gdignore too.
	for (const String &file : dir->get_files()) {
		dir->remove(file);
	}
	dir.unref();
	DirAccess::remove_absolute(p_dir);
}

static String _globalize(const String &p_path) {
	return ProjectSettings::get_singleton()->globalize_path(p_path);
}

static Dictionary _read_history() {
	if (!FileAccess::exists(StudioKimyaDeliverPage::HISTORY_PATH)) {
		return Dictionary();
	}
	const Variant parsed = JSON::parse_string(FileAccess::get_file_as_string(StudioKimyaDeliverPage::HISTORY_PATH));
	return parsed.get_type() == Variant::DICTIONARY ? Dictionary(parsed) : Dictionary();
}

static void _write_history(const Dictionary &p_history) {
	const Ref<FileAccess> file = FileAccess::open(StudioKimyaDeliverPage::HISTORY_PATH, FileAccess::WRITE);
	if (file.is_valid()) {
		file->store_string(JSON::stringify(p_history, "\t", false) + "\n");
	}
}

// ---------------------------------------------------------------------------------------------
// Settings.

void StudioKimyaDeliverPage::_refresh() {
	String error;
	const Dictionary output = StudioKimyaProject::read_output(error);
	size_label->set_text(vformat(TTR("%d x %d (the Output size in the project bar)"), int(output.get("width", 1920)), int(output.get("height", 1080))));

	const String chosen = shot_option->get_selected() >= 0 ? String(shot_option->get_item_metadata(shot_option->get_selected())) : String();
	shot_option->clear();
	const PackedStringArray paths = StudioKimyaGraph::list_shots();
	for (int i = 0; i < paths.size(); i++) {
		shot_option->add_item(paths[i].get_file().get_basename());
		shot_option->set_item_metadata(i, paths[i]);
		if (paths[i] == chosen) {
			shot_option->select(i);
		}
	}
	if (state == STATE_IDLE) {
		// The project's format and frame rate are the starting point each time the tab opens.
		const String project_format = output.get("format", "ogv");
		format_option->select(project_format == "mp4" ? 1 : 0);
		_refresh_fps();
		const int project_fps = int(output.get("fps", 12));
		for (int i = 0; i < fps_option->get_item_count(); i++) {
			if (fps_option->get_item_id(i) == project_fps) {
				fps_option->select(i);
			}
		}
	}
	const bool unsaved = unsaved_callback.is_valid() && bool(unsaved_callback.call());
	note_label->set_text(unsaved ? TTR("The Nodes or Timeline tab has unsaved edits. Deliver renders the saved files: Save All (Ctrl+S) first.") : String());
	note_label->set_visible(unsaved);
	_refresh_history();
	_update_controls();
}

void StudioKimyaDeliverPage::_refresh_fps() {
	const int format_index = format_option->get_selected();
	const int previous = fps_option->get_selected() >= 0 ? fps_option->get_selected_id() : 12;
	static const int ogv_rates[] = { 12, 24, 30 };
	static const int mp4_rates[] = { 24, 30, 60 };
	static const int png_rates[] = { 12, 24, 30, 60 };
	const int *rates = format_index == 0 ? ogv_rates : (format_index == 1 ? mp4_rates : png_rates);
	const int count = format_index == 2 ? 4 : 3;
	fps_option->clear();
	for (int i = 0; i < count; i++) {
		fps_option->add_item(vformat(TTR("%d fps"), rates[i]), rates[i]);
		if (rates[i] == previous) {
			fps_option->select(i);
		}
	}
}

void StudioKimyaDeliverPage::_update_controls() {
	const bool idle = state == STATE_IDLE;
	source_option->set_disabled(!idle);
	shot_option->set_disabled(!idle || source_option->get_selected() == 0);
	format_option->set_disabled(!idle);
	fps_option->set_disabled(!idle);
	quality_option->set_disabled(!idle || format_option->get_selected() == 2);
	render_button->set_disabled(!idle);
	cancel_button->set_disabled(idle);
	delete_button->set_disabled(!idle || !history->get_selected());
}

void StudioKimyaDeliverPage::_source_selected(int p_index) {
	_update_controls();
}

void StudioKimyaDeliverPage::_format_selected(int p_index) {
	_refresh_fps();
	_update_controls();
}

// ---------------------------------------------------------------------------------------------
// Rendering.

void StudioKimyaDeliverPage::_render_pressed() {
	if (state != STATE_IDLE) {
		return;
	}
	String error;
	const Dictionary output = StudioKimyaProject::read_output(error);
	const Size2i size(int(output.get("width", 1920)), int(output.get("height", 1080)));
	from_timeline = source_option->get_selected() == 0;
	format = format_option->get_selected() == 0 ? "ogv" : (format_option->get_selected() == 1 ? "mp4" : "png");
	quality = quality_option->get_selected();
	render_fps = MAX(1, fps_option->get_selected_id());
	shots.clear();

	PackedStringArray used;
	if (from_timeline) {
		sequence = StudioKimyaSequence::read(error);
		if (!error.is_empty()) {
			status_label->set_text(error);
			return;
		}
		const Array clips = sequence.get("clips", Array());
		if (clips.is_empty()) {
			status_label->set_text(TTR("The timeline has no clips. Add shots on the Timeline tab and save."));
			return;
		}
		for (int i = 0; i < clips.size(); i++) {
			const String path = Dictionary(clips[i]).get("shot_path", String());
			if (!used.has(path)) {
				used.push_back(path);
			}
		}
		duration = StudioKimyaSequence::total_length(sequence);
	} else {
		if (shot_option->get_selected() < 0) {
			status_label->set_text(TTR("No shots yet. Make one on the Nodes tab and save it."));
			return;
		}
		single_shot = shot_option->get_item_metadata(shot_option->get_selected());
		used.push_back(single_shot);
	}
	for (const String &path : used) {
		const Dictionary shot = StudioKimyaGraph::read_shot(path, error);
		if (shot.is_empty()) {
			status_label->set_text(error.is_empty() ? vformat(TTR("%s can't be read."), path) : error);
			return;
		}
		// A video still converting would render as a blank quad.
		const Array nodes = shot.get("nodes", Array());
		for (int i = 0; i < nodes.size(); i++) {
			const Dictionary node = nodes[i];
			const String video = Dictionary(node.get("params", Dictionary())).get("video_path", String());
			if (String(node.get("type", String())) == "video_plane" && StudioKimyaVideo::is_converting(video)) {
				status_label->set_text(vformat(TTR("%s is still converting. Render when it's done."), video.get_file()));
				return;
			}
		}
		shots[path] = shot;
	}
	if (!from_timeline) {
		duration = double(shots[single_shot].get("duration", 5.0));
	}
	frame_count = MAX(1, int(Math::round(duration * render_fps)));

	DirAccess::make_dir_recursive_absolute(RENDERS_DIR);
	_remove_folder(TEMP_DIR); // What an interrupted render left.
	DirAccess::make_dir_recursive_absolute(TEMP_DIR);
	{
		const Ref<FileAccess> ignore = FileAccess::open(String(TEMP_DIR).path_join(".gdignore"), FileAccess::WRITE); // Never imported.
	}

	const Dictionary now = Time::get_singleton()->get_datetime_dict_from_system();
	const String stamp = vformat("%04d%02d%02d_%02d%02d%02d", int(now["year"]), int(now["month"]), int(now["day"]), int(now["hour"]), int(now["minute"]), int(now["second"]));
	output_name = (from_timeline ? String("timeline") : single_shot.get_file().get_basename()) + "_" + stamp;

	render_view->set_size(size);
	live_path = String();
	frame_index = 0;
	capture_pending = false;
	started_msec = OS::get_singleton()->get_ticks_msec();
	state = STATE_RENDER;
	progress->set_value(0);
	status_label->set_text(TTR("Rendering frames..."));
	_update_controls();
}

void StudioKimyaDeliverPage::_set_live(const String &p_path) {
	_clear_live();
	live_path = p_path;
	live_shot = shots.has(p_path) ? shots[p_path] : Dictionary();
	if (live_shot.is_empty()) {
		return;
	}
	live = StudioKimyaGraph::build(live_shot);
	if (!live.root) {
		return;
	}
	render_view->add_child(live.root);
	bool has_light = false;
	for (const KeyValue<String, Vector<Node3D *>> &E : live.nodes) {
		has_light = has_light || String(StudioKimyaGraph::find_node(live_shot, E.key).get("type", String())) == "light";
	}
	render_sun->set_visible(!has_light);
	render_environment->set_environment(live.environment.is_valid() ? live.environment : default_environment);
}

void StudioKimyaDeliverPage::_clear_live() {
	Node3D *root = live.root;
	live = StudioKimyaGraph::Build(); // Drop the pointers before the tree is freed.
	if (root) {
		if (root->get_parent()) {
			root->get_parent()->remove_child(root);
		}
		memdelete(root);
	}
	live_path = String();
	live_shot = Dictionary();
}

bool StudioKimyaDeliverPage::_show_frame(double p_time, String &r_problem) {
	String path = single_shot;
	double shot_time = p_time;
	if (from_timeline) {
		const int index = StudioKimyaSequence::resolve(sequence, p_time, shot_time);
		path = index >= 0 ? String(Dictionary(Array(sequence["clips"])[index]).get("shot_path", String())) : String();
	}
	if (path != live_path) {
		_set_live(path);
	}
	if (!live.root) {
		r_problem = vformat(TTR("%s has no Render node."), path);
		return false;
	}
	if (!live.camera || !live.camera->is_inside_tree()) {
		r_problem = vformat(TTR("%s has no Camera wired to Render."), path);
		return false;
	}
	StudioKimyaGraph::apply(live_shot, live, shot_time, render_fps);
	// The same view the Timeline preview shows: the camera holder's pose, without any scale.
	Transform3D view = live.camera->get_parent_node_3d()->get_global_transform();
	view.basis.orthonormalize();
	render_camera->set_transform(view);
	render_camera->set_fov(live.camera->get_fov());
	render_camera->make_current();
	return true;
}

void StudioKimyaDeliverPage::_render_step() {
	if (capture_pending) {
		capture_pending = false;
		const Ref<Image> image = render_view->get_texture()->get_image();
		const String file = String(TEMP_DIR).path_join(vformat("f%08d.png", frame_index + 1));
		if (image.is_null() || image->save_png(file) != OK) {
			_finish(vformat(TTR("Couldn't write frame %d (%s)."), frame_index + 1, file), false);
			return;
		}
		frame_index++;
	}
	const double elapsed = double(OS::get_singleton()->get_ticks_msec() - started_msec) / 1000.0;
	progress->set_value(100.0 * frame_index / frame_count);
	frame_label->set_text(vformat(TTR("Frame %d / %d"), frame_index, frame_count));
	time_label->set_text(frame_index > 0 ? vformat(TTR("%s elapsed, about %s left"), _clock(elapsed), _clock(elapsed / frame_index * (frame_count - frame_index))) : vformat(TTR("%s elapsed"), _clock(elapsed)));
	if (frame_index >= frame_count) {
		_start_encode();
		return;
	}
	String problem;
	if (!_show_frame(frame_index / render_fps, problem)) {
		_finish(problem, false);
		return;
	}
	render_view->set_update_mode(SubViewport::UPDATE_ONCE); // Drawn after this tick; read on the next.
	capture_pending = true;
}

void StudioKimyaDeliverPage::_start_encode() {
	_clear_live();
	if (format == "png") {
		const String target = String(RENDERS_DIR).path_join(output_name + "_frames");
		if (DirAccess::rename_absolute(TEMP_DIR, target) != OK) {
			_finish(vformat(TTR("Couldn't move the frames to %s."), target), false);
			return;
		}
		_record(output_name + "_frames");
		_finish(vformat(TTR("Saved %d frames in %s."), frame_count, target), true);
		return;
	}

	List<String> args;
	const auto add = [&](const String &p_arg) {
		args.push_back(p_arg);
	};
	for (const char *arg : { "-y", "-hide_banner", "-nostats", "-loglevel", "error", "-progress", "pipe:1", "-framerate" }) {
		add(arg);
	}
	add(String::num(render_fps));
	add("-start_number");
	add("1");
	add("-i");
	add(_globalize(String(TEMP_DIR).path_join("f%08d.png")));
	const String audio = from_timeline ? String(sequence.get("audio_path", String())) : String();
	const bool has_audio = !audio.is_empty() && FileAccess::exists(audio);
	if (has_audio) {
		const double offset = sequence.get("audio_offset_sec", 0.0);
		if (offset < 0.0) {
			add("-ss"); // The music starts before the timeline does.
			add(String::num(-offset, 3));
		}
		add("-i");
		add(_globalize(audio));
		add("-map");
		add("0:v:0");
		add("-map");
		add("1:a:0");
		add("-af");
		// A later start is silence first; a short song is padded to the video's length.
		add((offset > 0.0 ? vformat("adelay=%d:all=1,", int(Math::round(offset * 1000.0))) : String()) + "apad");
	}
	add("-t");
	add(String::num(frame_count / render_fps, 3));
	add("-r");
	add(String::num(render_fps));
	add("-pix_fmt");
	add("yuv420p");
	if (format == "ogv") {
		static const char *video_q[] = { "9", "7", "5" };
		static const char *audio_q[] = { "6", "5", "3" };
		for (const char *arg : { "-c:v", "libtheora", "-q:v" }) {
			add(arg);
		}
		add(video_q[quality]);
		if (has_audio) {
			add("-c:a");
			add("libvorbis");
			add("-q:a");
			add(audio_q[quality]);
		}
	} else {
		static const char *crf[] = { "16", "20", "26" };
		static const char *speed[] = { "slow", "medium", "veryfast" };
		add("-c:v");
		add("libx264");
		add("-crf");
		add(crf[quality]);
		add("-preset");
		add(speed[quality]);
		if (has_audio) {
			add("-c:a");
			add("aac");
			add("-b:a");
			add("192k");
		}
		add("-movflags");
		add("+faststart");
	}
	add(_globalize(String(RENDERS_DIR).path_join(output_name + ".part." + format)));
	if (!ffmpeg.start(args)) {
		_finish(TTR("FFmpeg couldn't be started. Put it on PATH or set Editor Settings > Kimya > FFmpeg Path."), false);
		return;
	}
	state = STATE_ENCODE;
	progress->set_value(0);
	status_label->set_text(TTR("Encoding..."));
}

void StudioKimyaDeliverPage::_encode_step() {
	const double length = MAX(frame_count / render_fps, 0.001);
	if (ffmpeg.poll()) {
		const double done = CLAMP(ffmpeg.get_done() / length, 0.0, 1.0);
		progress->set_value(done * 100.0);
		frame_label->set_text(vformat(TTR("Encoding %d%%"), int(done * 100.0)));
		return;
	}
	const String part = String(RENDERS_DIR).path_join(output_name + ".part." + format);
	const String target = String(RENDERS_DIR).path_join(output_name + "." + format);
	if (ffmpeg.get_exit_code() != 0 || !FileAccess::exists(part) || DirAccess::rename_absolute(part, target) != OK) {
		DirAccess::remove_absolute(part);
		const PackedStringArray lines = ffmpeg.get_log_tail().strip_edges().split("\n");
		_finish(vformat(TTR("FFmpeg failed (exit code %d): %s"), ffmpeg.get_exit_code(), lines.is_empty() ? String() : lines[lines.size() - 1]), false);
		return;
	}
	_remove_folder(TEMP_DIR);
	_record(output_name + "." + format);
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(target);
	}
	_finish(vformat(TTR("Saved %s."), target), true);
}

void StudioKimyaDeliverPage::_cancel_pressed() {
	if (state == STATE_ENCODE) {
		ffmpeg.cancel();
		DirAccess::remove_absolute(String(RENDERS_DIR).path_join(output_name + ".part." + format));
	}
	if (state != STATE_IDLE) {
		_finish(TTR("Cancelled."), false);
	}
}

void StudioKimyaDeliverPage::_finish(const String &p_message, bool p_ok) {
	_clear_live();
	if (!p_ok) {
		_remove_folder(TEMP_DIR);
	}
	render_view->set_update_mode(SubViewport::UPDATE_DISABLED);
	state = STATE_IDLE;
	capture_pending = false;
	if (p_ok) {
		progress->set_value(100);
	}
	status_label->set_text(p_message);
	_refresh_history();
	_update_controls();
}

void StudioKimyaDeliverPage::_record(const String &p_file) {
	Dictionary history_data = _read_history();
	Dictionary record;
	record["format"] = format;
	record["fps"] = render_fps;
	record["frames"] = frame_count;
	record["duration_sec"] = frame_count / render_fps;
	record["source"] = from_timeline ? String("timeline") : single_shot;
	record["created"] = Time::get_singleton()->get_datetime_string_from_system(false, true);
	history_data[p_file] = record;
	_write_history(history_data);
}

// ---------------------------------------------------------------------------------------------
// History.

void StudioKimyaDeliverPage::_refresh_history() {
	history->clear();
	TreeItem *root = history->create_item();
	if (!DirAccess::dir_exists_absolute(RENDERS_DIR)) {
		return;
	}
	const Dictionary records = _read_history();
	PackedStringArray names;
	for (const String &file : DirAccess::get_files_at(RENDERS_DIR)) {
		const String extension = file.get_extension().to_lower();
		if ((extension == "ogv" || extension == "mp4") && !file.contains(".part.")) {
			names.push_back(file);
		}
	}
	for (const String &folder : DirAccess::get_directories_at(RENDERS_DIR)) {
		if (folder.ends_with("_frames")) {
			names.push_back(folder);
		}
	}
	names.sort();
	names.reverse(); // Newest first: names end with their date.
	for (const String &name : names) {
		const String path = String(RENDERS_DIR).path_join(name);
		const bool folder = name.ends_with("_frames");
		uint64_t bytes = 0;
		if (folder) {
			for (const String &file : DirAccess::get_files_at(path)) {
				bytes += _file_size(path.path_join(file));
			}
		} else {
			bytes = _file_size(path);
		}
		const Dictionary record = records.get(name, Dictionary());
		TreeItem *item = history->create_item(root);
		item->set_text(0, name);
		item->set_metadata(0, name);
		item->set_text(1, folder ? String("PNG") : name.get_extension().to_upper());
		item->set_text(2, record.has("duration_sec") ? _clock(record["duration_sec"]) + vformat(" (%d fps)", int(record.get("fps", 0))) : String("?"));
		item->set_text(3, _size_text(bytes));
		item->set_tooltip_text(0, record.is_empty() ? path : vformat(TTR("%s\nFrom %s, %s"), path, String(record.get("source", "")), String(record.get("created", ""))));
	}
}

void StudioKimyaDeliverPage::_history_selected() {
	_update_controls();
}

void StudioKimyaDeliverPage::_open_folder_pressed() {
	DirAccess::make_dir_recursive_absolute(RENDERS_DIR);
	OS::get_singleton()->shell_open(_globalize(RENDERS_DIR));
}

void StudioKimyaDeliverPage::_delete_pressed() {
	const TreeItem *item = history->get_selected();
	if (!item) {
		return;
	}
	delete_dialog->set_text(vformat(TTR("Move %s to the system Trash?"), String(item->get_metadata(0))));
	delete_dialog->popup_centered();
}

void StudioKimyaDeliverPage::_delete_confirmed() {
	const TreeItem *item = history->get_selected();
	if (!item || state != STATE_IDLE) {
		return;
	}
	const String name = item->get_metadata(0);
	const String path = String(RENDERS_DIR).path_join(name);
	if (OS::get_singleton()->move_to_trash(_globalize(path)) != OK) {
		status_label->set_text(vformat(TTR("Couldn't move %s to the Trash."), path));
		return;
	}
	Dictionary records = _read_history();
	if (records.has(name)) {
		records.erase(name);
		_write_history(records);
	}
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->scan_changes();
	}
	status_label->set_text(vformat(TTR("Moved %s to the Trash."), name));
	_refresh_history();
	_update_controls();
}

// ---------------------------------------------------------------------------------------------

void StudioKimyaDeliverPage::_notification(int p_what) {
	if (p_what == NOTIFICATION_VISIBILITY_CHANGED && is_visible_in_tree()) {
		_refresh();
	} else if (p_what == NOTIFICATION_PROCESS) {
		// Runs with the tab hidden too, so a render finishes behind other tabs.
		if (state == STATE_RENDER) {
			_render_step();
		} else if (state == STATE_ENCODE) {
			_encode_step();
		}
	}
}

static Label *_field(Control *p_parent, const String &p_name, Control *p_control) {
	HBoxContainer *row = memnew(HBoxContainer);
	p_parent->add_child(row);
	Label *label = memnew(Label);
	label->set_text(p_name);
	label->set_custom_minimum_size(Size2(110, 0) * EDSCALE);
	row->add_child(label);
	p_control->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	row->add_child(p_control);
	return label;
}

static Label *_heading(Control *p_parent, const String &p_text) {
	Label *label = memnew(Label);
	label->set_text(p_text);
	label->add_theme_color_override(SceneStringName(font_color), Color(0.75, 0.85, 1.0));
	p_parent->add_child(label);
	return label;
}

StudioKimyaDeliverPage::StudioKimyaDeliverPage() {
	HSplitContainer *split = memnew(HSplitContainer);
	split->set_v_size_flags(SIZE_EXPAND_FILL);
	add_child(split);

	// Left: what to render and how.
	ScrollContainer *settings_scroll = memnew(ScrollContainer);
	settings_scroll->set_h_size_flags(SIZE_EXPAND_FILL);
	settings_scroll->set_stretch_ratio(0.45);
	settings_scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	split->add_child(settings_scroll);
	VBoxContainer *settings = memnew(VBoxContainer);
	settings->set_h_size_flags(SIZE_EXPAND_FILL);
	settings_scroll->add_child(settings);

	_heading(settings, TTR("Export Source"));
	source_option = memnew(OptionButton);
	source_option->add_item(TTR("Full Timeline Sequence"));
	source_option->add_item(TTR("Single Shot"));
	source_option->set_tooltip_text(TTR("Full Timeline: every clip in order, with the Timeline's music. Single Shot: one shot, silent."));
	source_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioKimyaDeliverPage::_source_selected));
	_field(settings, TTR("Source"), source_option);
	shot_option = memnew(OptionButton);
	_field(settings, TTR("Shot"), shot_option);

	settings->add_child(memnew(HSeparator));
	_heading(settings, TTR("Format and Encoding"));
	format_option = memnew(OptionButton);
	format_option->add_item(TTR("Shika Studio Cutscene (.ogv, Theora + Vorbis)"));
	format_option->add_item(TTR("Music Video Master (.mp4, H.264 + AAC)"));
	format_option->add_item(TTR("PNG Frame Sequence"));
	format_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioKimyaDeliverPage::_format_selected));
	_field(settings, TTR("Format"), format_option);
	fps_option = memnew(OptionButton);
	_field(settings, TTR("Frame Rate"), fps_option);
	quality_option = memnew(OptionButton);
	quality_option->add_item(TTR("High"));
	quality_option->add_item(TTR("Medium"));
	quality_option->add_item(TTR("Draft"));
	_field(settings, TTR("Quality"), quality_option);
	size_label = memnew(Label);
	_field(settings, TTR("Size"), size_label);

	note_label = memnew(Label);
	note_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	note_label->add_theme_color_override(SceneStringName(font_color), Color(1.0, 0.8, 0.45));
	note_label->hide();
	settings->add_child(note_label);

	settings->add_child(memnew(HSeparator));
	HBoxContainer *buttons = memnew(HBoxContainer);
	settings->add_child(buttons);
	render_button = memnew(Button);
	render_button->set_text(TTR("Render"));
	render_button->set_custom_minimum_size(Size2(100, 32) * EDSCALE);
	render_button->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaDeliverPage::_render_pressed));
	buttons->add_child(render_button);
	cancel_button = memnew(Button);
	cancel_button->set_text(TTR("Cancel"));
	cancel_button->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaDeliverPage::_cancel_pressed));
	buttons->add_child(cancel_button);
	progress = memnew(ProgressBar);
	settings->add_child(progress);
	frame_label = memnew(Label);
	settings->add_child(frame_label);
	time_label = memnew(Label);
	settings->add_child(time_label);
	status_label = memnew(Label);
	status_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	settings->add_child(status_label);

	// Right: what's been rendered.
	VBoxContainer *history_box = memnew(VBoxContainer);
	history_box->set_h_size_flags(SIZE_EXPAND_FILL);
	history_box->set_stretch_ratio(0.55);
	split->add_child(history_box);
	_heading(history_box, TTR("Render History (res://renders)"));
	history = memnew(Tree);
	history->set_v_size_flags(SIZE_EXPAND_FILL);
	history->set_columns(4);
	history->set_column_titles_visible(true);
	history->set_column_title(0, TTR("File"));
	history->set_column_title(1, TTR("Format"));
	history->set_column_title(2, TTR("Length"));
	history->set_column_title(3, TTR("Size"));
	history->set_column_expand(0, true);
	for (int c = 1; c < 4; c++) {
		history->set_column_expand(c, false);
		history->set_column_custom_minimum_width(c, 90 * EDSCALE);
	}
	history->set_hide_root(true);
	history->set_select_mode(Tree::SELECT_ROW);
	history->connect("item_selected", callable_mp(this, &StudioKimyaDeliverPage::_history_selected));
	history_box->add_child(history);
	HBoxContainer *history_buttons = memnew(HBoxContainer);
	history_box->add_child(history_buttons);
	Button *open_button = memnew(Button);
	open_button->set_text(TTR("Open Renders Folder"));
	open_button->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaDeliverPage::_open_folder_pressed));
	history_buttons->add_child(open_button);
	delete_button = memnew(Button);
	delete_button->set_text(TTR("Delete Render"));
	delete_button->set_tooltip_text(TTR("Move the selected render to the system Trash."));
	delete_button->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaDeliverPage::_delete_pressed));
	history_buttons->add_child(delete_button);
	delete_dialog = memnew(ConfirmationDialog);
	delete_dialog->set_title(TTR("Delete Render"));
	delete_dialog->connect("confirmed", callable_mp(this, &StudioKimyaDeliverPage::_delete_confirmed));
	add_child(delete_dialog);

	// The hidden renderer: its own 3D world, drawn only when a frame is wanted.
	render_view = memnew(SubViewport);
	render_view->set_use_own_world_3d(true);
	render_view->set_update_mode(SubViewport::UPDATE_DISABLED);
	render_view->set_size(Size2i(1920, 1080));
	add_child(render_view);
	render_camera = memnew(Camera3D);
	render_view->add_child(render_camera);
	default_environment.instantiate();
	default_environment->set_background(Environment::BG_COLOR);
	default_environment->set_bg_color(Color(0.18, 0.2, 0.24));
	default_environment->set_ambient_source(Environment::AMBIENT_SOURCE_COLOR);
	default_environment->set_ambient_light_color(Color(0.65, 0.67, 0.72));
	default_environment->set_ambient_light_energy(0.6);
	render_environment = memnew(WorldEnvironment);
	render_environment->set_environment(default_environment);
	render_view->add_child(render_environment);
	render_sun = memnew(DirectionalLight3D);
	render_sun->set_rotation_degrees(Vector3(-50, -30, 0));
	render_sun->set_shadow(true);
	render_view->add_child(render_sun);

	_refresh_fps();
	_update_controls();
	set_process(true);
}

StudioKimyaDeliverPage::~StudioKimyaDeliverPage() {
	ffmpeg.cancel();
}
