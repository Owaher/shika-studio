/**************************************************************************/
/*  studio_kimya_deliver_page.h                                           */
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

#pragma once

#include "core/templates/hash_map.h"
#include "editor/plugins/studio_kimya_graph.h"
#include "editor/plugins/studio_kimya_video.h"
#include "scene/gui/box_container.h"
#include "scene/resources/environment.h"

class Button;
class Camera3D;
class CheckBox;
class ColorRect;
class TextureRect;
class ConfirmationDialog;
class DirectionalLight3D;
class Label;
class OptionButton;
class ProgressBar;
class SpinBox;
class SubViewport;
class Tree;
class WorldEnvironment;

// The Deliver tab (see KIMYA_SPEC.md, "Deliver page"): renders the whole timeline (with its music) or one
// shot, frame by frame through a hidden SubViewport at the output size, into PNGs under
// res://renders/.tmp_frames, then encodes them with FFmpeg into res://renders (.ogv or .mp4), or keeps them as
// a PNG sequence. One frame per editor frame, so the editor keeps running; Cancel stops either stage.
class StudioKimyaDeliverPage : public VBoxContainer {
	GDCLASS(StudioKimyaDeliverPage, VBoxContainer);

	enum State {
		STATE_IDLE,
		STATE_RENDER,
		STATE_ENCODE,
	};

	State state = STATE_IDLE;
	Callable unsaved_callback; // () -> bool: the Nodes or Timeline tab has unsaved edits.

	// The render in progress.
	bool from_timeline = true;
	Dictionary sequence; // The timeline, as saved.
	String single_shot;
	String format; // "ogv", "mp4" or "png".
	int quality = 0; // 0 High, 1 Medium, 2 Draft: the x264 speed preset.
	int quality_value = 16; // x264 CRF (0 to 51, lower is better) or Theora quality (0 to 10, higher is better).
	int video_kbps = 0; // A target video bitrate instead of quality_value; 0 is off.
	int audio_kbps = 192;
	bool yuv420 = true; // MP4 only; off writes yuv444p.
	Size2i render_size = Size2i(1920, 1080);
	double estimate_bytes = 0.0; // The uncalibrated size guess for this render (0 with a target bitrate).
	double render_fps = 12.0;
	double duration = 0.0;
	int frame_count = 0;
	int frame_index = 0; // Frames written.
	bool capture_pending = false; // A frame was drawn this tick; read it on the next.
	uint64_t started_msec = 0;
	String output_name; // The file name without extension.
	HashMap<String, Dictionary> shots; // Read once when the render starts.
	String live_path;
	Dictionary live_shot;
	StudioKimyaGraph::Build live;
	StudioKimyaFFmpeg ffmpeg;

	SubViewport *render_view = nullptr;
	Camera3D *render_camera = nullptr;
	ColorRect *render_backdrop = nullptr; // Black over the 3D view: gaps and behind videos.
	TextureRect *render_video = nullptr; // A video clip's frame.
	StudioKimyaVideoDecoder video;
	String video_path; // What the decoder has open.
	HashMap<String, String> video_files; // Video clip path -> the .ogv to play, found when the render starts.
	WorldEnvironment *render_environment = nullptr;
	DirectionalLight3D *render_sun = nullptr;
	Ref<Environment> default_environment;

	OptionButton *source_option = nullptr;
	OptionButton *shot_option = nullptr;
	OptionButton *format_option = nullptr;
	SpinBox *fps_spin = nullptr;
	OptionButton *quality_option = nullptr;
	Label *quality_value_label = nullptr;
	SpinBox *quality_spin = nullptr;
	SpinBox *bitrate_spin = nullptr;
	OptionButton *audio_option = nullptr;
	CheckBox *yuv_check = nullptr;
	Label *estimate_time_label = nullptr;
	Label *estimate_size_label = nullptr;
	Label *size_label = nullptr;
	Label *note_label = nullptr;
	Button *render_button = nullptr;
	Button *cancel_button = nullptr;
	ProgressBar *progress = nullptr;
	Label *frame_label = nullptr;
	Label *time_label = nullptr;
	Label *status_label = nullptr;
	Tree *history = nullptr;
	Button *delete_button = nullptr;
	ConfirmationDialog *delete_dialog = nullptr;

	// What the estimates are made from, read when the tab is shown.
	double timeline_duration = 0.0;
	bool timeline_has_audio = false;
	HashMap<String, double> shot_durations;
	double estimate_poll = 0.0; // Since the project bar's Output size was last looked at.

	void _refresh();
	void _read_sources();
	void _apply_quality_preset();
	void _quality_selected(int p_index);
	void _number_changed(double p_value);
	void _option_changed(int p_index);
	void _update_estimates();
	void _refresh_history();
	void _update_controls();
	void _source_selected(int p_index);
	void _format_selected(int p_index);

	void _render_pressed();
	void _cancel_pressed();
	void _render_step();
	void _encode_step();
	void _start_encode();
	bool _show_frame(double p_time, String &r_problem);
	void _set_live(const String &p_path);
	void _clear_live();
	void _finish(const String &p_message, bool p_ok);
	void _record(const String &p_file);

	void _open_folder_pressed();
	void _history_selected();
	void _delete_pressed();
	void _delete_confirmed();

protected:
	void _notification(int p_what);

public:
	static constexpr const char *RENDERS_DIR = "res://renders";
	static constexpr const char *TEMP_DIR = "res://renders/.tmp_frames";
	static constexpr const char *HISTORY_PATH = "res://renders/kimya_renders.json";

	void set_unsaved_callback(const Callable &p_callback) { unsaved_callback = p_callback; }
	bool is_busy() const { return state != STATE_IDLE; }

	StudioKimyaDeliverPage();
	~StudioKimyaDeliverPage();
};
