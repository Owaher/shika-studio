/**************************************************************************/
/*  studio_kimya_video.h                                                  */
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

#include "core/io/file_access.h"
#include "core/os/process_id.h"
#include "core/string/ustring.h"
#include "core/templates/list.h"
#include "core/variant/dictionary.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/gui/dialogs.h"
#include "scene/resources/video_stream.h"

class Button;
class CheckBox;
class HSlider;
class Label;
class Material;
class OptionButton;
class ProgressBar;
class QuadMesh;
class ShaderMaterial;
class SpinBox;
class StandardMaterial3D;
class TextureRect;

// One FFmpeg process on non-blocking pipes (see KIMYA_SPEC.md, "Video conversion progress"): call poll()
// every frame until it returns false; both pipes are drained so FFmpeg never stalls. Pass "-progress pipe:1"
// for get_done(). Copies share the process; nothing is killed unless cancel() is called.
class StudioKimyaFFmpeg {
	ProcessID pid = 0;
	bool running = false;
	int exit_code = -1;
	Ref<FileAccess> output;
	Ref<FileAccess> log;
	String output_tail;
	String log_tail;
	double duration = 0.0;
	double done = 0.0;

public:
	static String get_executable(); // Editor Settings > Kimya > FFmpeg Path, else "ffmpeg".
	bool start(const List<String> &p_args);
	bool poll(); // True while it runs.
	bool is_running() const { return running; }
	int get_exit_code() const { return exit_code; } // -1 until it ends.
	double get_duration() const { return duration; } // Of its first input, from its log; 0 until known.
	double get_done() const { return done; } // Seconds of output written.
	String get_log_tail() const { return log_tail; }
	void cancel();
};

// Video clips for the VideoPlane node (see KIMYA_SPEC.md, "VideoPlane"). Godot plays Ogg Theora only, so
// .mp4 / .mov / .webm files are converted with FFmpeg into cached .ogv files, in the background.
namespace StudioKimyaVideo {
inline constexpr const char *CACHE_DIR = "res://renders/video_cache";

void register_settings(); // Editor Settings > Kimya > FFmpeg Path ("" runs ffmpeg from PATH).
// The .ogv to play for p_source. "" with r_problem when there is none (yet): a conversion that isn't
// running is started here.
String resolve(const String &p_source, String &r_problem);
// Finishes any conversion that has ended. The number goes up each time one does, so a viewer can rebuild.
int poll();
bool is_converting(const String &p_source);
// 0..1 of p_source's running conversion; -1 while FFmpeg hasn't said how long the video is.
float get_progress(const String &p_source);
// The audio of a video as res://assets/audio/<name>_<hash>.wav, made with FFmpeg (waits for it; an existing file
// is reused). "" with r_error when there is none.
String extract_audio(const String &p_source, String &r_error);
} // namespace StudioKimyaVideo

// One frame of an .ogv at a time: the plane and the trim dialog's preview seek the same way.
class StudioKimyaVideoDecoder {
	Ref<VideoStreamPlayback> playback;
	double shown = -1.0; // The video time of the current frame.

public:
	bool open(const String &p_path);
	void close();
	bool is_open() const { return playback.is_valid(); }
	double get_length() const; // Seconds; 0 when unknown.
	void show_time(double p_video_time);
	Ref<Texture2D> get_texture() const;
	Size2i get_size() const; // The video's pixels; (0, 0) when unknown.
};

// A quad that shows one frame of a video, chosen by time: nothing plays on its own.
class StudioKimyaVideoPlane : public MeshInstance3D {
	GDCLASS(StudioKimyaVideoPlane, MeshInstance3D);

	StudioKimyaVideoDecoder video;
	Ref<QuadMesh> quad;
	Ref<StandardMaterial3D> standard;
	Ref<ShaderMaterial> keyed; // Used instead of standard with a chroma key.

public:
	// p_billboard: "disabled", "enabled" or "fixed_y". Returns false when p_path can't be opened.
	bool open(const String &p_path, bool p_shaded, bool p_chroma_key, const String &p_billboard);
	double get_length() const; // Seconds; 0 when unknown.
	Size2i get_pixel_size() const { return video.get_size(); }
	// Puts the frame at p_video_time (seconds) on the quad.
	void show_time(double p_video_time);
	void set_look(double p_width_m, double p_opacity, const Color &p_key_color, double p_key_threshold);
};

// The trim dialog's bar: the whole video, the Start Marker (drag it) and the part this shot plays.
class StudioKimyaVideoTrimBar : public Control {
	GDCLASS(StudioKimyaVideoTrimBar, Control);

	double length = 1.0;
	double in_offset = 0.0;
	double span = 0.0; // Video seconds the shot plays from the marker.
	double playhead = 0.0;
	bool dragging = false;
	Callable changed; // (double in_offset).

	double _time_at(real_t p_x) const;

protected:
	void _notification(int p_what);

public:
	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	void set_changed_callback(const Callable &p_callback) { changed = p_callback; }
	void set_values(double p_length, double p_in_offset, double p_span, double p_playhead);
};

// "Trim and Configure Video...": preview, trim bar and every VideoPlane setting. Edits apply at once
// through the callback, (String parameter, Variant value), so keys and undo work as in the inspector.
class StudioKimyaVideoTrimDialog : public AcceptDialog {
	GDCLASS(StudioKimyaVideoTrimDialog, AcceptDialog);

	Callable edit_callback;
	Dictionary values;
	String source;
	double shot_duration = 5.0;
	double preview_time = 0.0;
	bool playing = false;
	bool updating = false;
	StudioKimyaVideoDecoder video;

	TextureRect *preview = nullptr;
	Button *play_button = nullptr;
	HSlider *scrubber = nullptr;
	Label *time_label = nullptr;
	StudioKimyaVideoTrimBar *bar = nullptr;
	Label *status_label = nullptr;
	ProgressBar *progress = nullptr;
	SpinBox *in_spin = nullptr;
	SpinBox *entry_spin = nullptr;
	SpinBox *speed_spin = nullptr;
	CheckBox *loop_check = nullptr;
	SpinBox *width_spin = nullptr;
	OptionButton *billboard_option = nullptr;
	SpinBox *opacity_spin = nullptr;
	CheckBox *unshaded_check = nullptr;

	double _length() const;
	double _span() const;
	void _set_value(const String &p_param, const Variant &p_value);
	void _match_resolution_pressed();
	void _open_video();
	void _refresh();
	void _play_pressed();
	void _scrubbed(double p_value);
	void _marker_dragged(double p_in_offset);
	void _number_changed(double p_value, const String &p_param);
	void _loop_toggled(bool p_pressed);
	void _unshaded_toggled(bool p_pressed);
	void _billboard_selected(int p_index);

protected:
	void _notification(int p_what);

public:
	void set_edit_callback(const Callable &p_callback) { edit_callback = p_callback; }
	// p_values holds the node's video parameters as they are at the current time.
	void open_for(const Dictionary &p_values, double p_shot_duration);

	StudioKimyaVideoTrimDialog();
};
