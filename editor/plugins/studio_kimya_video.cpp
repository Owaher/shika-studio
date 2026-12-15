/**************************************************************************/
/*  studio_kimya_video.cpp                                                */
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

#include "studio_kimya_video.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/input/input_event.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/list.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/label.h"
#include "scene/gui/option_button.h"
#include "scene/gui/progress_bar.h"
#include "scene/gui/slider.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/texture_rect.h"
#include "scene/main/scene_tree.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "scene/resources/material.h"
#include "scene/resources/shader.h"

static constexpr const char *SETTING_FFMPEG = "kimya/ffmpeg_path";

using Job = StudioKimyaFFmpeg;

// Cache path -> the FFmpeg process writing it. On the heap and freed when empty, so no pipe outlives the engine.
using JobMap = HashMap<String, Job>;
static JobMap *jobs = nullptr;
static HashSet<String> failed; // Cache paths that didn't convert, so they aren't retried on every rebuild.
static int finished = 0;

void StudioKimyaVideo::register_settings() {
	if (!EditorSettings::get_singleton()) {
		return;
	}
	EDITOR_DEF(SETTING_FFMPEG, "");
	EditorSettings::get_singleton()->add_property_hint(PropertyInfo(Variant::STRING, SETTING_FFMPEG, PROPERTY_HINT_GLOBAL_FILE));
}

static String _part_path(const String &p_cache) {
	return p_cache.get_basename() + ".part.ogv";
}

// The source's modification time is part of the name, so a changed file is converted again.
static String _cache_path(const String &p_source) {
	const String stamp = p_source + "|" + String::num_uint64(FileAccess::get_modified_time(p_source));
	return String(StudioKimyaVideo::CACHE_DIR).path_join(p_source.get_file().get_basename() + "_" + String::num_uint64(stamp.hash(), 16) + ".ogv");
}

static String _read_pipe(const Ref<FileAccess> &p_pipe) {
	if (p_pipe.is_null()) {
		return String();
	}
	const uint64_t available = p_pipe->get_length();
	if (available == 0) {
		return String();
	}
	Vector<uint8_t> buffer;
	buffer.resize(available);
	const uint64_t read = p_pipe->get_buffer(buffer.ptrw(), available);
	return String::utf8((const char *)buffer.ptr(), read);
}

String StudioKimyaVideo::extract_audio(const String &p_source, String &r_error) {
	r_error = String();
	if (!FileAccess::exists(p_source)) {
		r_error = vformat(TTR("%s doesn't exist."), p_source);
		return String();
	}
	const String stamp = p_source + "|" + String::num_uint64(FileAccess::get_modified_time(p_source));
	const String target = String("res://assets/audio").path_join(p_source.get_file().get_basename() + "_" + String::num_uint64(stamp.hash(), 16) + ".wav");
	if (FileAccess::exists(target)) {
		return target;
	}
	DirAccess::make_dir_recursive_absolute("res://assets/audio");
	ProjectSettings *project = ProjectSettings::get_singleton();
	List<String> args;
	for (const String &arg : { String("-y"), String("-hide_banner"), String("-loglevel"), String("error"), String("-i"), project->globalize_path(p_source),
				 String("-vn"), String("-c:a"), String("pcm_s16le"), project->globalize_path(target) }) {
		args.push_back(arg);
	}
	String output;
	int exit_code = -1;
	const Error err = OS::get_singleton()->execute(StudioKimyaFFmpeg::get_executable(), args, &output, &exit_code, true);
	if (err != OK || exit_code != 0 || !FileAccess::exists(target)) {
		DirAccess::remove_absolute(target);
		r_error = err != OK ? String(TTR("FFmpeg couldn't be started (on PATH, or Editor Settings > Kimya > FFmpeg Path).")) : vformat(TTR("No audio could be taken from %s. %s"), p_source.get_file(), output.strip_edges().right(200));
		return String();
	}
	return target;
}

String StudioKimyaFFmpeg::get_executable() {
	const String path = EditorSettings::get_singleton() ? String(EDITOR_GET(SETTING_FFMPEG)) : String();
	return path.is_empty() ? String("ffmpeg") : path;
}

bool StudioKimyaFFmpeg::start(const List<String> &p_args) {
	const Dictionary process = OS::get_singleton()->execute_with_pipe(get_executable(), p_args, false);
	if (!process.has("pid")) {
		return false;
	}
	pid = int64_t(process["pid"]);
	output = process["stdio"];
	log = process["stderr"];
	running = true;
	exit_code = -1;
	duration = 0.0;
	done = 0.0;
	return true;
}

bool StudioKimyaFFmpeg::poll() {
	if (!running) {
		return false;
	}
	const bool alive = OS::get_singleton()->is_process_running(pid);
	log_tail += _read_pipe(log);
	if (duration <= 0.0) {
		const int at = log_tail.find("Duration: ");
		const int end = at < 0 ? -1 : log_tail.find(",", at);
		if (end > at) {
			const PackedStringArray parts = log_tail.substr(at + 10, end - at - 10).split(":");
			if (parts.size() == 3) {
				duration = parts[0].to_float() * 3600.0 + parts[1].to_float() * 60.0 + parts[2].to_float();
			}
		}
	}
	log_tail = log_tail.right(1500);
	output_tail += _read_pipe(output);
	const int at = output_tail.rfind("out_time_us=");
	const int end = at < 0 ? -1 : output_tail.find("\n", at);
	if (end > at) {
		done = output_tail.substr(at + 12, end - at - 12).to_float() / 1000000.0;
	}
	output_tail = output_tail.right(400);
	if (!alive) {
		running = false;
		exit_code = OS::get_singleton()->get_process_exit_code(pid);
		output.unref(); // Closes the pipes.
		log.unref();
	}
	return running;
}

void StudioKimyaFFmpeg::cancel() {
	if (running) {
		OS::get_singleton()->kill(pid);
		running = false;
		exit_code = -1;
		output.unref();
		log.unref();
	}
}

// Runs every frame while anything converts, so a conversion finishes even with its page closed.
static void _pump() {
	if (!jobs) {
		return;
	}
	Vector<String> ended;
	for (KeyValue<String, Job> &E : *jobs) {
		if (!E.value.poll()) {
			ended.push_back(E.key);
		}
	}
	for (const String &cache : ended) {
		const bool ok = (*jobs)[cache].get_exit_code() == 0 && FileAccess::exists(_part_path(cache));
		jobs->erase(cache);
		// Only a finished file gets the cache name, so a half-written one is never played.
		if (!ok || DirAccess::rename_absolute(_part_path(cache), cache) != OK) {
			DirAccess::remove_absolute(_part_path(cache));
			failed.insert(cache);
		}
		finished++;
	}
	if (jobs->is_empty()) {
		memdelete(jobs);
		jobs = nullptr;
		if (SceneTree::get_singleton()) {
			SceneTree::get_singleton()->disconnect("process_frame", callable_mp_static(&_pump));
		}
	}
}

String StudioKimyaVideo::resolve(const String &p_source, String &r_problem) {
	r_problem = String();
	if (p_source.is_empty()) {
		r_problem = TTR("No video chosen.");
		return String();
	}
	if (!FileAccess::exists(p_source)) {
		r_problem = vformat(TTR("%s doesn't exist."), p_source);
		return String();
	}
	const String extension = p_source.get_extension().to_lower();
	if (extension == "ogv") {
		return p_source;
	}
	if (extension != "mp4" && extension != "mov" && extension != "webm") {
		r_problem = vformat(TTR("%s: use .ogv, .mp4, .mov or .webm."), p_source.get_file());
		return String();
	}
	const String cache = _cache_path(p_source);
	if (FileAccess::exists(cache)) {
		return cache;
	}
	const String converting = vformat(TTR("Converting %s to .ogv..."), p_source.get_file());
	if (jobs && jobs->has(cache)) {
		r_problem = converting;
		return String();
	}
	const String missing = vformat(TTR("%s couldn't be converted. Check the file and FFmpeg (on PATH, or Editor Settings > Kimya > FFmpeg Path), then restart the editor."), p_source.get_file());
	if (failed.has(cache)) {
		r_problem = missing;
		return String();
	}
	DirAccess::make_dir_recursive_absolute(CACHE_DIR);
	ProjectSettings *project = ProjectSettings::get_singleton();
	List<String> args;
	for (const String &arg : { String("-y"), String("-hide_banner"), String("-nostats"), String("-loglevel"), String("info"), String("-progress"), String("pipe:1"), String("-i"), project->globalize_path(p_source),
				 String("-an"), String("-c:v"), String("libtheora"), String("-q:v"), String("7"), String("-g"), String("12"),
				 String("-pix_fmt"), String("yuv420p"), String("-vf"), String("scale=trunc(iw/2)*2:trunc(ih/2)*2"),
				 project->globalize_path(_part_path(cache)) }) {
		args.push_back(arg);
	}
	// Non-blocking pipes: the editor keeps running while FFmpeg works.
	Job job;
	if (!job.start(args)) {
		failed.insert(cache);
		r_problem = missing;
		return String();
	}
	if (!jobs) {
		jobs = memnew(JobMap);
		if (SceneTree::get_singleton()) {
			SceneTree::get_singleton()->connect("process_frame", callable_mp_static(&_pump));
		}
	}
	(*jobs)[cache] = job;
	r_problem = converting;
	return String();
}

int StudioKimyaVideo::poll() {
	_pump();
	return finished;
}

bool StudioKimyaVideo::is_converting(const String &p_source) {
	return jobs && !p_source.is_empty() && jobs->has(_cache_path(p_source));
}

float StudioKimyaVideo::get_progress(const String &p_source) {
	if (!is_converting(p_source)) {
		return -1.0f;
	}
	const Job &job = (*jobs)[_cache_path(p_source)];
	return job.get_duration() > 0.0 ? float(CLAMP(job.get_done() / job.get_duration(), 0.0, 1.0)) : -1.0f;
}

// The playback wants somewhere to put its sound; a video plane is silent.
static int _discard_audio(void *p_udata, const float *p_data, int p_frames) {
	return p_frames;
}

// Godot's own billboard maths, for the chroma-key shader.
static String _key_shader_code(bool p_shaded, const String &p_billboard) {
	String code = "shader_type spatial;\nrender_mode blend_mix, cull_disabled, depth_prepass_alpha";
	code += p_shaded ? ";\n" : ", unshaded;\n";
	code += "uniform sampler2D video : source_color, filter_linear;\n"
			"uniform vec3 key_color : source_color;\n"
			"uniform float threshold;\n"
			"uniform float opacity;\n";
	if (p_billboard == "enabled") {
		code += "void vertex() {\n"
				"	MODELVIEW_MATRIX = VIEW_MATRIX * mat4(INV_VIEW_MATRIX[0] * length(MODEL_MATRIX[0]), INV_VIEW_MATRIX[1] * length(MODEL_MATRIX[1]), INV_VIEW_MATRIX[2] * length(MODEL_MATRIX[2]), MODEL_MATRIX[3]);\n"
				"	MODELVIEW_NORMAL_MATRIX = mat3(MODELVIEW_MATRIX);\n"
				"}\n";
	} else if (p_billboard == "fixed_y") {
		code += "void vertex() {\n"
				"	MODELVIEW_MATRIX = VIEW_MATRIX * mat4(vec4(normalize(cross(vec3(0.0, 1.0, 0.0), INV_VIEW_MATRIX[2].xyz)), 0.0) * length(MODEL_MATRIX[0]), vec4(0.0, 1.0, 0.0, 0.0) * length(MODEL_MATRIX[1]), vec4(normalize(cross(INV_VIEW_MATRIX[0].xyz, vec3(0.0, 1.0, 0.0))), 0.0) * length(MODEL_MATRIX[2]), MODEL_MATRIX[3]);\n"
				"	MODELVIEW_NORMAL_MATRIX = mat3(MODELVIEW_MATRIX);\n"
				"}\n";
	}
	code += "void fragment() {\n"
			"	vec4 c = texture(video, UV);\n"
			"	ALBEDO = c.rgb;\n"
			"	ALPHA = opacity * smoothstep(threshold, threshold + 0.1, distance(c.rgb, key_color));\n"
			"}\n";
	return code;
}

bool StudioKimyaVideoDecoder::open(const String &p_path) {
	close();
	if (p_path.is_empty()) {
		return false;
	}
	const Ref<VideoStream> stream = ResourceLoader::load(p_path, "VideoStream");
	if (stream.is_null()) {
		return false;
	}
	playback = stream->instantiate_playback();
	if (playback.is_null()) {
		return false;
	}
	playback->set_mix_callback(&_discard_audio, nullptr);
	return true;
}

void StudioKimyaVideoDecoder::close() {
	playback.unref();
	shown = -1.0;
}

double StudioKimyaVideoDecoder::get_length() const {
	return playback.is_valid() ? MAX(0.0, double(playback->get_length())) : 0.0;
}

Size2i StudioKimyaVideoDecoder::get_size() const {
	const Ref<Texture2D> texture = get_texture();
	return texture.is_valid() ? Size2i(texture->get_width(), texture->get_height()) : Size2i();
}

Ref<Texture2D> StudioKimyaVideoDecoder::get_texture() const {
	return playback.is_valid() ? Ref<Texture2D>(playback->get_texture()) : Ref<Texture2D>();
}

void StudioKimyaVideoDecoder::show_time(double p_video_time) {
	if (playback.is_null() || (shown >= 0.0 && Math::is_equal_approx(p_video_time, shown))) {
		return;
	}
	if (!playback->is_playing()) {
		playback->play(); // Decoding needs a running stream; only update() moves it.
		shown = -1.0;
	}
	const double ahead = p_video_time - shown;
	if (shown >= 0.0 && ahead > 0.0 && ahead <= 0.5) {
		playback->update(ahead); // Decoding forward is far cheaper than a seek.
	} else {
		playback->seek(MAX(0.0, p_video_time - 0.001));
		playback->update(0.001);
	}
	shown = p_video_time;
}

bool StudioKimyaVideoPlane::open(const String &p_path, bool p_shaded, bool p_chroma_key, const String &p_billboard) {
	quad.instantiate();
	quad->set_size(Size2(1.6, 0.9));
	set_mesh(quad);
	standard.instantiate();
	standard->set_shading_mode(p_shaded ? BaseMaterial3D::SHADING_MODE_PER_PIXEL : BaseMaterial3D::SHADING_MODE_UNSHADED);
	standard->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
	standard->set_billboard_mode(p_billboard == "enabled" ? BaseMaterial3D::BILLBOARD_ENABLED : (p_billboard == "fixed_y" ? BaseMaterial3D::BILLBOARD_FIXED_Y : BaseMaterial3D::BILLBOARD_DISABLED));
	standard->set_flag(BaseMaterial3D::FLAG_BILLBOARD_KEEP_SCALE, true);
	set_material_override(standard);
	// Unshaded planes are a flat picture: no light on them and no shadow from them.
	set_cast_shadows_setting(p_shaded ? SHADOW_CASTING_SETTING_DOUBLE_SIDED : SHADOW_CASTING_SETTING_OFF);
	if (p_chroma_key) {
		Ref<Shader> shader;
		shader.instantiate();
		shader->set_code(_key_shader_code(p_shaded, p_billboard));
		keyed.instantiate();
		keyed->set_shader(shader);
		set_material_override(keyed);
	}
	return video.open(p_path); // False leaves a plain placeholder quad.
}

double StudioKimyaVideoPlane::get_length() const {
	return video.get_length();
}

void StudioKimyaVideoPlane::show_time(double p_video_time) {
	video.show_time(p_video_time);
}

void StudioKimyaVideoPlane::set_look(double p_width_m, double p_opacity, const Color &p_key_color, double p_key_threshold) {
	if (quad.is_null()) {
		return;
	}
	const Ref<Texture2D> texture = video.get_texture();
	const Size2 pixels = texture.is_valid() ? Size2(texture->get_width(), texture->get_height()) : Size2();
	const double aspect = pixels.x > 0 && pixels.y > 0 ? double(pixels.x) / pixels.y : 16.0 / 9.0;
	const double width = MAX(p_width_m, 0.001);
	const Size2 size(width, width / aspect);
	if (!quad->get_size().is_equal_approx(size)) {
		quad->set_size(size);
	}
	const float opacity = CLAMP(p_opacity, 0.0, 1.0);
	if (keyed.is_valid()) {
		keyed->set_shader_parameter("video", texture);
		keyed->set_shader_parameter("key_color", p_key_color);
		keyed->set_shader_parameter("threshold", p_key_threshold);
		keyed->set_shader_parameter("opacity", opacity);
	} else {
		standard->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, texture);
		standard->set_albedo(video.is_open() ? Color(1, 1, 1, opacity) : Color(0.15, 0.15, 0.2, opacity));
		// The depth pre-pass lets a see-through lit plane still cast its shadow.
		const bool lit = standard->get_shading_mode() != BaseMaterial3D::SHADING_MODE_UNSHADED;
		standard->set_transparency(opacity < 1.0f ? (lit ? BaseMaterial3D::TRANSPARENCY_ALPHA_DEPTH_PRE_PASS : BaseMaterial3D::TRANSPARENCY_ALPHA) : BaseMaterial3D::TRANSPARENCY_DISABLED);
	}
}

// ---------------------------------------------------------------------------------------------
// Trim bar.

double StudioKimyaVideoTrimBar::_time_at(real_t p_x) const {
	const double time = CLAMP(double(p_x) / MAX(double(get_size().x), 1.0), 0.0, 1.0) * length;
	return Math::round(time * 100.0) / 100.0;
}

void StudioKimyaVideoTrimBar::set_values(double p_length, double p_in_offset, double p_span, double p_playhead) {
	length = MAX(p_length, 0.01);
	in_offset = p_in_offset;
	span = p_span;
	playhead = p_playhead;
	queue_redraw();
}

void StudioKimyaVideoTrimBar::gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid() && button->get_button_index() == MouseButton::LEFT) {
		dragging = button->is_pressed();
		if (dragging) {
			changed.call(_time_at(button->get_position().x));
		}
		accept_event();
		return;
	}
	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid() && dragging) {
		changed.call(_time_at(motion->get_position().x));
		accept_event();
	}
}

void StudioKimyaVideoTrimBar::_notification(int p_what) {
	if (p_what != NOTIFICATION_DRAW) {
		return;
	}
	const Size2 size = get_size();
	const real_t to_x = size.x / real_t(length);
	draw_rect(Rect2(Point2(), size), Color(0.12, 0.12, 0.15));
	const real_t start = CLAMP(real_t(in_offset) * to_x, real_t(0), size.x);
	const real_t end = CLAMP(real_t(in_offset + span) * to_x, start, size.x);
	draw_rect(Rect2(start, 0, end - start, size.y), Color(0.3, 0.6, 1.0, 0.35));
	draw_line(Point2(end, 0), Point2(end, size.y), Color(0.3, 0.6, 1.0), 2 * EDSCALE);
	draw_line(Point2(start, 0), Point2(start, size.y), Color(1.0, 0.8, 0.3), 3 * EDSCALE);
	const real_t tip = 8 * EDSCALE;
	Vector<Point2> marker;
	marker.push_back(Point2(start - tip, 0));
	marker.push_back(Point2(start + tip, 0));
	marker.push_back(Point2(start, tip * real_t(1.4)));
	draw_colored_polygon(marker, Color(1.0, 0.8, 0.3));
	const real_t head = CLAMP(real_t(playhead) * to_x, real_t(0), size.x);
	draw_line(Point2(head, 0), Point2(head, size.y), Color(1, 1, 1, 0.8), EDSCALE);
}

// ---------------------------------------------------------------------------------------------
// Trim dialog.

static String _clock(double p_seconds) {
	const int minutes = int(p_seconds / 60.0);
	return vformat("%02d:%05.2f", minutes, p_seconds - minutes * 60.0);
}

double StudioKimyaVideoTrimDialog::_length() const {
	const double length = video.get_length();
	// An unknown length still gets a usable bar.
	return length > 0.0 ? length : MAX(10.0, double(values.get("in_offset_sec", 0.0)) + _span());
}

// What the shot plays: the clip only starts at its entry time.
double StudioKimyaVideoTrimDialog::_span() const {
	return MAX(0.0, shot_duration - double(values.get("start_time_sec", 0.0))) * MAX(0.0, double(values.get("speed", 1.0)));
}

void StudioKimyaVideoTrimDialog::_set_value(const String &p_param, const Variant &p_value) {
	values[p_param] = p_value;
	edit_callback.call(p_param, p_value);
	_refresh();
}

void StudioKimyaVideoTrimDialog::_open_video() {
	String problem;
	const String playable = StudioKimyaVideo::resolve(source, problem);
	const bool converting = StudioKimyaVideo::is_converting(source);
	progress->set_visible(converting);
	if (converting) {
		const float done = StudioKimyaVideo::get_progress(source);
		progress->set_indeterminate(done < 0.0f);
		progress->set_value(MAX(done, 0.0f) * 100.0f);
		status_label->set_text(TTR("Converting video..."));
	} else if (!playable.is_empty()) {
		status_label->set_text(TTR("Loading video..."));
		if (video.open(playable)) {
			status_label->set_text(video.get_length() > 0.0 ? String() : TTR("This video doesn't report its length."));
		} else {
			status_label->set_text(vformat(TTR("%s can't be played."), playable));
			source = String(); // Don't try again every frame.
		}
		_refresh();
	} else {
		status_label->set_text(problem);
	}
	status_label->set_visible(!status_label->get_text().is_empty());
}

// The node does the work ("match_resolution"); the width box follows it.
void StudioKimyaVideoTrimDialog::_match_resolution_pressed() {
	const Size2i pixels = video.get_size();
	if (pixels.x <= 0) {
		status_label->set_text(TTR("The video's size isn't known yet (still converting?)."));
		return;
	}
	values["width_m"] = pixels.x / 1000.0;
	width_spin->set_value_no_signal(pixels.x / 1000.0);
	edit_callback.call("match_resolution", true);
	status_label->set_text(vformat(TTR("%d x %d px: the plane is %s x %s m."), pixels.x, pixels.y, String::num(pixels.x / 1000.0, 3), String::num(pixels.y / 1000.0, 3)));
	_refresh();
}

void StudioKimyaVideoTrimDialog::_refresh() {
	const double length = _length();
	const double in = double(values.get("in_offset_sec", 0.0));
	preview_time = CLAMP(preview_time, 0.0, length);
	video.show_time(preview_time);
	preview->set_texture(video.get_texture());
	updating = true;
	scrubber->set_max(length);
	scrubber->set_value_no_signal(preview_time);
	updating = false;
	time_label->set_text(_clock(preview_time) + " / " + (video.get_length() > 0.0 ? _clock(length) : String("--:--")));
	bar->set_values(length, in, _span(), preview_time);
}

void StudioKimyaVideoTrimDialog::_play_pressed() {
	playing = !playing && video.is_open();
	play_button->set_text(playing ? TTR("Pause") : TTR("Play"));
}

void StudioKimyaVideoTrimDialog::_scrubbed(double p_value) {
	if (!updating) {
		preview_time = p_value;
		_refresh();
	}
}

void StudioKimyaVideoTrimDialog::_marker_dragged(double p_in_offset) {
	preview_time = p_in_offset;
	in_spin->set_value_no_signal(p_in_offset);
	_set_value("in_offset_sec", p_in_offset);
}

void StudioKimyaVideoTrimDialog::_number_changed(double p_value, const String &p_param) {
	if (p_param == "in_offset_sec") {
		preview_time = p_value;
	}
	_set_value(p_param, p_value);
}

void StudioKimyaVideoTrimDialog::_loop_toggled(bool p_pressed) {
	_set_value("loop", p_pressed);
}

void StudioKimyaVideoTrimDialog::_lit_toggled(bool p_pressed) {
	_set_value("shaded", p_pressed);
}

void StudioKimyaVideoTrimDialog::_billboard_selected(int p_index) {
	_set_value("billboard", billboard_option->get_item_metadata(p_index));
}

void StudioKimyaVideoTrimDialog::open_for(const Dictionary &p_values, double p_shot_duration) {
	values = p_values.duplicate();
	shot_duration = p_shot_duration;
	source = values.get("video_path", String());
	video.close();
	playing = false;
	play_button->set_text(TTR("Play"));
	in_spin->set_value_no_signal(values.get("in_offset_sec", 0.0));
	entry_spin->set_value_no_signal(values.get("start_time_sec", 0.0));
	speed_spin->set_value_no_signal(values.get("speed", 1.0));
	loop_check->set_pressed_no_signal(values.get("loop", false));
	width_spin->set_value_no_signal(values.get("width_m", 4.0));
	opacity_spin->set_value_no_signal(values.get("opacity", 1.0));
	lit_check->set_pressed_no_signal(bool(values.get("shaded", false)));
	for (int i = 0; i < billboard_option->get_item_count(); i++) {
		if (String(billboard_option->get_item_metadata(i)) == String(values.get("billboard", "disabled"))) {
			billboard_option->select(i);
		}
	}
	preview_time = values.get("in_offset_sec", 0.0);
	popup_centered_clamped(Size2i(Size2(680, 760) * EDSCALE), 0.9);
	_open_video();
	_refresh();
}

void StudioKimyaVideoTrimDialog::_notification(int p_what) {
	if (p_what == NOTIFICATION_VISIBILITY_CHANGED) {
		set_process(is_visible());
		if (!is_visible()) {
			playing = false;
			video.close();
			preview->set_texture(Ref<Texture2D>());
		}
	} else if (p_what == NOTIFICATION_PROCESS) {
		if (!video.is_open()) {
			if (!source.is_empty()) {
				_open_video();
			}
			return;
		}
		if (playing) {
			const double in = double(values.get("in_offset_sec", 0.0));
			const double length = _length();
			const bool loop = values.get("loop", false);
			preview_time += get_process_delta_time() * double(values.get("speed", 1.0));
			// Plays what the shot would, then starts again at the marker.
			const double end = loop ? length : MIN(length, in + _span());
			if (preview_time >= end) {
				preview_time = in;
			}
			_refresh();
		}
	}
}

static VBoxContainer *_section(Control *p_parent, const String &p_title) {
	Label *title = memnew(Label);
	title->set_text(p_title);
	title->add_theme_color_override("font_color", Color(0.55, 0.75, 1.0));
	p_parent->add_child(title);
	VBoxContainer *box = memnew(VBoxContainer);
	p_parent->add_child(box);
	return box;
}

static void _row(Control *p_parent, const String &p_name, Control *p_field) {
	HBoxContainer *row = memnew(HBoxContainer);
	p_parent->add_child(row);
	Label *label = memnew(Label);
	label->set_text(p_name);
	label->set_custom_minimum_size(Size2(170, 0) * EDSCALE);
	row->add_child(label);
	p_field->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	row->add_child(p_field);
}

static SpinBox *_spin(double p_min, double p_max, double p_step) {
	SpinBox *spin = memnew(SpinBox);
	spin->set_min(p_min);
	spin->set_max(p_max);
	spin->set_step(p_step);
	return spin;
}

StudioKimyaVideoTrimDialog::StudioKimyaVideoTrimDialog() {
	set_title(TTR("Trim and Configure Video"));
	set_ok_button_text(TTR("Close"));

	VBoxContainer *box = memnew(VBoxContainer);
	add_child(box);

	preview = memnew(TextureRect);
	preview->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
	preview->set_stretch_mode(TextureRect::STRETCH_KEEP_ASPECT_CENTERED);
	preview->set_custom_minimum_size(Size2(480, 270) * EDSCALE);
	preview->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	box->add_child(preview);

	HBoxContainer *transport = memnew(HBoxContainer);
	box->add_child(transport);
	play_button = memnew(Button);
	play_button->set_text(TTR("Play"));
	play_button->set_custom_minimum_size(Size2(64, 0) * EDSCALE);
	play_button->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaVideoTrimDialog::_play_pressed));
	transport->add_child(play_button);
	scrubber = memnew(HSlider);
	scrubber->set_step(0.01);
	scrubber->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	scrubber->set_v_size_flags(Control::SIZE_SHRINK_CENTER);
	scrubber->connect(SceneStringName(value_changed), callable_mp(this, &StudioKimyaVideoTrimDialog::_scrubbed));
	transport->add_child(scrubber);
	time_label = memnew(Label);
	transport->add_child(time_label);

	bar = memnew(StudioKimyaVideoTrimBar);
	bar->set_custom_minimum_size(Size2(0, 44) * EDSCALE);
	bar->set_tooltip_text(TTR("The whole video. Drag the yellow Start Marker; the blue part is what this shot plays."));
	bar->set_changed_callback(callable_mp(this, &StudioKimyaVideoTrimDialog::_marker_dragged));
	box->add_child(bar);

	status_label = memnew(Label);
	status_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	status_label->set_custom_minimum_size(Size2(480, 0) * EDSCALE);
	box->add_child(status_label);
	progress = memnew(ProgressBar);
	progress->hide();
	box->add_child(progress);

	VBoxContainer *timing = _section(box, TTR("Timing and Playback"));
	in_spin = _spin(0, 36000, 0.01);
	entry_spin = _spin(0, 3600, 0.01);
	speed_spin = _spin(0, 16, 0.01);
	_row(timing, TTR("Start Marker (s)"), in_spin);
	_row(timing, TTR("Shot Entry Time (s)"), entry_spin);
	_row(timing, TTR("Speed"), speed_spin);
	loop_check = memnew(CheckBox);
	_row(timing, TTR("Loop"), loop_check);

	VBoxContainer *framing = _section(box, TTR("3D Plane and Framing"));
	width_spin = _spin(0.01, 1000, 0.01);
	_row(framing, TTR("Width (m)"), width_spin);
	billboard_option = memnew(OptionButton);
	const char *modes[] = { "disabled", "fixed_y", "enabled" };
	const char *names[] = { TTRC("Off"), TTRC("Y-Axis"), TTRC("Full") };
	for (int i = 0; i < 3; i++) {
		billboard_option->add_item(TTRGET(names[i]));
		billboard_option->set_item_metadata(i, modes[i]);
	}
	_row(framing, TTR("Billboard"), billboard_option);
	Button *match = memnew(Button);
	match->set_text(TTR("Match Video Resolution"));
	match->set_tooltip_text(TTR("Sizes the plane from the video's pixels (1000 px = 1 m) and makes its scale even, so nothing is stretched."));
	match->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaVideoTrimDialog::_match_resolution_pressed));
	framing->add_child(match);

	VBoxContainer *appearance = _section(box, TTR("Appearance"));
	opacity_spin = _spin(0, 1, 0.01);
	_row(appearance, TTR("Opacity"), opacity_spin);
	lit_check = memnew(CheckBox);
	lit_check->set_text(TTR("Affected by Lights & Shadows"));
	lit_check->set_tooltip_text(TTR("On: scene lights fall on the plane and it casts and receives shadows. Off: the video shows as it is."));
	appearance->add_child(lit_check);

	in_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioKimyaVideoTrimDialog::_number_changed).bind(String("in_offset_sec")));
	entry_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioKimyaVideoTrimDialog::_number_changed).bind(String("start_time_sec")));
	speed_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioKimyaVideoTrimDialog::_number_changed).bind(String("speed")));
	width_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioKimyaVideoTrimDialog::_number_changed).bind(String("width_m")));
	opacity_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioKimyaVideoTrimDialog::_number_changed).bind(String("opacity")));
	loop_check->connect(SceneStringName(toggled), callable_mp(this, &StudioKimyaVideoTrimDialog::_loop_toggled));
	lit_check->connect(SceneStringName(toggled), callable_mp(this, &StudioKimyaVideoTrimDialog::_lit_toggled));
	billboard_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioKimyaVideoTrimDialog::_billboard_selected));
}
