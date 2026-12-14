/**************************************************************************/
/*  studio_kimya_timeline_page.cpp                                        */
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

#include "studio_kimya_timeline_page.h"

#include "core/input/input.h"
#include "core/input/input_event.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/method_bind.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/plugins/studio_kimya_project.h"
#include "editor/plugins/studio_kimya_video.h"
#include "editor/plugins/studio_prop_viewport.h"
#include "editor/themes/editor_scale.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/node_3d.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/gui/aspect_ratio_container.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/separator.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/split_container.h"
#include "scene/gui/text_edit.h"
#include "scene/main/viewport.h"
#include "servers/audio/audio_stream.h"

static constexpr int GUTTER = 90;
static constexpr int RULER = 22;
static constexpr int VIDEO_TRACK = 46;
static constexpr int AUDIO_TRACK = 66;
static constexpr int EDGE = 6; // Pixels around a clip edge or marker that grab it.
static constexpr int SNAP_PIXELS = 10;
static constexpr int PEAK_BUCKETS = 6000;

// Peak levels of a .wav (PCM 8 / 16 / 24 / 32 bit or 32-bit float), read straight from the file so it doesn't
// matter how the editor imported it. Empty for anything else.
static Vector<float> _wav_peaks(const String &p_path) {
	Vector<float> peaks;
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ);
	if (file.is_null() || file->get_length() < 44) {
		return peaks;
	}
	if (file->get_32() != 0x46464952) { // "RIFF"
		return peaks;
	}
	file->get_32();
	if (file->get_32() != 0x45564157) { // "WAVE"
		return peaks;
	}
	int format = 0;
	int channels = 0;
	int bits = 0;
	while (file->get_position() + 8 <= file->get_length()) {
		const uint32_t id = file->get_32();
		const uint64_t size = file->get_32();
		const uint64_t next = file->get_position() + size + (size & 1);
		if (id == 0x20746d66) { // "fmt "
			format = file->get_16();
			channels = file->get_16();
			file->get_32(); // Sample rate.
			file->get_32(); // Bytes per second.
			file->get_16(); // Block size.
			bits = file->get_16();
			if (format == 0xFFFE && size >= 26) { // Extensible: the real format opens the sub-format.
				file->seek(file->get_position() + 8);
				format = file->get_16();
			}
		} else if (id == 0x61746164) { // "data"
			const int width = bits / 8;
			if (channels < 1 || channels > 32 || !((format == 1 && width >= 1 && width <= 4) || (format == 3 && width == 4))) {
				return peaks;
			}
			const uint64_t frame = uint64_t(width) * channels;
			const uint64_t frames = MIN(size, file->get_length() - file->get_position()) / frame;
			if (frames == 0) {
				return peaks;
			}
			const int buckets = int(MIN(uint64_t(PEAK_BUCKETS), frames));
			peaks.resize_initialized(buckets);
			float *out = peaks.ptrw();
			Vector<uint8_t> buffer;
			buffer.resize(4096 * frame);
			uint64_t done = 0;
			while (done < frames) {
				const uint64_t count = MIN(uint64_t(4096), frames - done);
				if (file->get_buffer(buffer.ptrw(), count * frame) != count * frame) {
					break;
				}
				const uint8_t *bytes = buffer.ptr();
				for (uint64_t f = 0; f < count; f++) {
					const int bucket = int((done + f) * buckets / frames);
					for (int c = 0; c < channels; c++) {
						const uint8_t *s = bytes + f * frame + c * width;
						float level = 0.0f;
						if (format == 3) {
							const uint32_t raw = uint32_t(s[0]) | (uint32_t(s[1]) << 8) | (uint32_t(s[2]) << 16) | (uint32_t(s[3]) << 24);
							float value = 0.0f;
							memcpy(&value, &raw, 4);
							level = Math::abs(value);
						} else if (width == 1) {
							level = Math::abs(int(s[0]) - 128) / 128.0f;
						} else {
							// The top two bytes are enough for a waveform.
							level = Math::abs(int(int16_t(uint16_t(s[width - 2]) | (uint16_t(s[width - 1]) << 8)))) / 32768.0f;
						}
						out[bucket] = MAX(out[bucket], MIN(level, 1.0f));
					}
				}
				done += count;
			}
			return peaks;
		}
		file->seek(next);
	}
	return peaks;
}

// ---------------------------------------------------------------------------------------------
// StudioKimyaTracks.

Array StudioKimyaTracks::_clips() const {
	return data.get("clips", Array());
}

Array StudioKimyaTracks::_markers() const {
	return data.get("beat_markers", Array());
}

real_t StudioKimyaTracks::_gutter() const {
	return GUTTER * EDSCALE;
}

real_t StudioKimyaTracks::_time_to_x(double p_time) const {
	return _gutter() + real_t((p_time - view_start) * pixels_per_second * EDSCALE);
}

double StudioKimyaTracks::_x_to_time(real_t p_x) const {
	return view_start + (p_x - _gutter()) / (pixels_per_second * EDSCALE);
}

int StudioKimyaTracks::_clip_at(real_t p_x, int &r_edge) const {
	const Array clips = _clips();
	r_edge = 0;
	double start = 0.0;
	for (int i = 0; i < clips.size(); i++) {
		const double end = start + StudioKimyaSequence::clip_length(clips[i]);
		const real_t left = _time_to_x(start);
		const real_t right = _time_to_x(end);
		if (p_x >= left && p_x < right) {
			const real_t grab = MIN(real_t(EDGE * EDSCALE), (right - left) / 3);
			r_edge = p_x < left + grab ? -1 : (p_x >= right - grab ? 1 : 0);
			return i;
		}
		start = end;
	}
	return -1;
}

int StudioKimyaTracks::_marker_at(real_t p_x) const {
	const Array markers = _markers();
	int hit = -1;
	real_t best = EDGE * EDSCALE;
	for (int i = 0; i < markers.size(); i++) {
		const real_t d = Math::abs(_time_to_x(markers[i]) - p_x);
		if (d < best) {
			best = d;
			hit = i;
		}
	}
	return hit;
}

// Where a dragged clip would land: before the first clip whose middle is right of the mouse.
int StudioKimyaTracks::_drop_index(real_t p_x) const {
	const Array clips = _clips();
	double start = 0.0;
	for (int i = 0; i < clips.size(); i++) {
		const double length = StudioKimyaSequence::clip_length(clips[i]);
		if (p_x < _time_to_x(start + length * 0.5)) {
			return i;
		}
		start += length;
	}
	return clips.size();
}

// Trimming moves in_sec or out_sec. Later clips follow, and with snapping on the clip's end lands on a beat.
void StudioKimyaTracks::_trim(real_t p_x) {
	const Array clips = _clips();
	if (selected_clip < 0 || selected_clip >= clips.size()) {
		return;
	}
	Dictionary clip = clips[selected_clip];
	const double delta = (p_x - press_x) / (pixels_per_second * EDSCALE);
	const double start = StudioKimyaSequence::clip_start(data, selected_clip);
	const double in = clip["in_sec"];
	const double out = clip["out_sec"];
	double length = drag == DRAG_IN ? out - (drag_origin + delta) : (drag_origin + delta) - in;
	length = MAX(length, StudioKimyaSequence::MIN_CLIP);
	if (bool(data.get("snap_to_beats", true))) {
		const double range = SNAP_PIXELS / pixels_per_second;
		const double snapped = StudioKimyaSequence::snap_to_marker(data, start + length, range) - start;
		if (snapped >= StudioKimyaSequence::MIN_CLIP) {
			length = snapped;
		}
	} else {
		length = MAX(Math::round(length * fps) / fps, StudioKimyaSequence::MIN_CLIP); // Whole frames.
	}
	if (drag == DRAG_IN) {
		clip["in_sec"] = MAX(0.0, out - length);
	} else {
		clip["out_sec"] = in + length;
	}
}

void StudioKimyaTracks::_changed() {
	queue_redraw();
	if (changed_callback.is_valid()) {
		changed_callback.call();
	}
}

void StudioKimyaTracks::set_data(const Dictionary &p_data, double p_fps) {
	data = p_data;
	fps = MAX(p_fps, 1.0);
	selected_clip = MIN(selected_clip, int(_clips().size()) - 1);
	selected_marker = MIN(selected_marker, int(_markers().size()) - 1);
	queue_redraw();
}

void StudioKimyaTracks::set_audio(const Vector<float> &p_peaks, double p_length) {
	peaks = p_peaks;
	audio_length = p_length;
	queue_redraw();
}

void StudioKimyaTracks::set_time(double p_time) {
	time = p_time;
	// Follow the playhead off the right or left side.
	const double shown = MAX(1.0, double(get_size().x - _gutter())) / (pixels_per_second * EDSCALE);
	if (drag == DRAG_NONE && (time < view_start || time > view_start + shown)) {
		view_start = MAX(0.0, time - shown * 0.1);
	}
	queue_redraw();
}

bool StudioKimyaTracks::delete_selection() {
	Array markers = _markers();
	Array clips = _clips();
	if (selected_marker >= 0 && selected_marker < markers.size()) {
		markers.remove_at(selected_marker);
		selected_marker = -1;
	} else if (selected_clip >= 0 && selected_clip < clips.size()) {
		clips.remove_at(selected_clip);
		selected_clip = -1;
	} else {
		return false;
	}
	_changed();
	return true;
}

void StudioKimyaTracks::set_callbacks(const Callable &p_seek, const Callable &p_changed, const Callable &p_open) {
	seek_callback = p_seek;
	changed_callback = p_changed;
	open_callback = p_open;
}

void StudioKimyaTracks::_notification(int p_what) {
	if (p_what != NOTIFICATION_DRAW) {
		return;
	}
	const Size2 size = get_size();
	const real_t ruler = RULER * EDSCALE;
	const real_t video_top = ruler + 2 * EDSCALE;
	const real_t video_height = VIDEO_TRACK * EDSCALE;
	const real_t audio_top = video_top + video_height + 4 * EDSCALE;
	const real_t audio_height = MAX(real_t(AUDIO_TRACK * EDSCALE), size.y - audio_top - 2 * EDSCALE);
	const Ref<Font> font = get_theme_font(SNAME("font"), SNAME("Label"));
	const int font_size = MAX(8, get_theme_font_size(SNAME("font_size"), SNAME("Label")) - 2);
	draw_rect(Rect2(Point2(), size), Color(0.09, 0.1, 0.12));
	draw_rect(Rect2(0, 0, size.x, ruler), Color(0.14, 0.15, 0.18));

	// Ruler: a labelled tick every so many seconds.
	double step = 1.0;
	for (const double candidate : { 1.0, 2.0, 5.0, 10.0, 30.0, 60.0, 120.0, 300.0, 600.0 }) {
		step = candidate;
		if (candidate * pixels_per_second >= 50) {
			break;
		}
	}
	const double right_time = _x_to_time(size.x);
	for (double t = Math::floor(view_start / step) * step; t <= right_time; t += step) {
		const real_t x = _time_to_x(t);
		draw_line(Vector2(x, ruler - 8 * EDSCALE), Vector2(x, size.y), Color(1, 1, 1, 0.1));
		draw_string(font, Vector2(x + 2 * EDSCALE, 11 * EDSCALE), vformat("%d:%02d", int(t) / 60, int(t) % 60), HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, Color(1, 1, 1, 0.6));
	}

	// Video / Shot track.
	const Array clips = _clips();
	double start = 0.0;
	for (int i = 0; i < clips.size(); i++) {
		const Dictionary clip = clips[i];
		const double length = StudioKimyaSequence::clip_length(clip);
		const real_t left = _time_to_x(start);
		const real_t width = _time_to_x(start + length) - left;
		const Rect2 box(left + 1, video_top, MAX(width - 2, real_t(2)), video_height);
		draw_rect(box, i == selected_clip ? Color(0.35, 0.5, 0.8) : Color(0.24, 0.34, 0.55));
		draw_rect(box, i == selected_clip ? Color(1, 1, 1) : Color(1, 1, 1, 0.25), false);
		const real_t text_width = box.size.x - 8 * EDSCALE;
		if (text_width > 12 * EDSCALE) {
			const String path = clip.get("shot_path", String());
			draw_string(font, box.position + Vector2(4, 14) * EDSCALE, path.get_file().get_basename(), HORIZONTAL_ALIGNMENT_LEFT, text_width, font_size, Color(1, 1, 1));
			draw_string(font, box.position + Vector2(4, 30) * EDSCALE, vformat("%s - %s s", String::num(clip.get("in_sec", 0.0), 2), String::num(clip.get("out_sec", 0.0), 2)), HORIZONTAL_ALIGNMENT_LEFT, text_width, font_size, Color(1, 1, 1, 0.65));
		}
		start += length;
	}
	if (drag == DRAG_CLIP && drag_moved) {
		const double at = StudioKimyaSequence::clip_start(data, _drop_index(mouse_x));
		const real_t x = _time_to_x(at);
		draw_line(Vector2(x, video_top - 2 * EDSCALE), Vector2(x, video_top + video_height + 2 * EDSCALE), Color(1.0, 0.85, 0.2), 3 * EDSCALE);
	}

	// Audio track: the waveform, or plain bars when there are no peaks to show.
	draw_rect(Rect2(0, audio_top, size.x, audio_height), Color(0.12, 0.14, 0.13));
	const double offset = data.get("audio_offset_sec", 0.0);
	const real_t middle = audio_top + audio_height * 0.5;
	if (audio_length > 0.0) {
		for (real_t x = MAX(_gutter(), _time_to_x(offset)); x < MIN(size.x, _time_to_x(offset + audio_length)); x += 2 * EDSCALE) {
			const double from = (_x_to_time(x) - offset) / audio_length;
			const double to = (_x_to_time(x + 2 * EDSCALE) - offset) / audio_length;
			float level = 0.0f;
			if (peaks.is_empty()) {
				const int bar = int(Math::floor(from * audio_length * 8.0));
				level = 0.25f + 0.2f * float(StudioKimyaGraph::noise(5, bar + 0.5));
			} else {
				const int first = CLAMP(int(from * peaks.size()), 0, peaks.size() - 1);
				const int last = CLAMP(int(to * peaks.size()), first, peaks.size() - 1);
				for (int p = first; p <= last; p++) {
					level = MAX(level, peaks[p]);
				}
			}
			const real_t half = MAX(real_t(0.5), real_t(level) * audio_height * 0.48f);
			draw_line(Vector2(x, middle - half), Vector2(x, middle + half), peaks.is_empty() ? Color(0.45, 0.6, 0.5, 0.7) : Color(0.45, 0.85, 0.6), 1.4 * EDSCALE);
		}
	}

	const Array markers = _markers();
	for (int i = 0; i < markers.size(); i++) {
		const real_t x = _time_to_x(markers[i]);
		if (x < _gutter() || x > size.x) {
			continue;
		}
		const Color color = i == selected_marker ? Color(1, 1, 1) : Color(1.0, 0.75, 0.3, 0.8);
		draw_line(Vector2(x, audio_top), Vector2(x, audio_top + audio_height), Color(color, 0.45));
		const Vector<Vector2> head = { Vector2(x - 4 * EDSCALE, audio_top), Vector2(x + 4 * EDSCALE, audio_top), Vector2(x, audio_top + 7 * EDSCALE) };
		draw_colored_polygon(head, color);
	}

	// Track names cover whatever scrolled under them.
	draw_rect(Rect2(0, ruler, _gutter(), size.y - ruler), Color(0.11, 0.12, 0.15));
	draw_string(font, Vector2(6 * EDSCALE, video_top + 20 * EDSCALE), TTR("Video / Shot"), HORIZONTAL_ALIGNMENT_LEFT, _gutter() - 8 * EDSCALE, font_size, Color(1, 1, 1, 0.8));
	draw_string(font, Vector2(6 * EDSCALE, audio_top + 20 * EDSCALE), TTR("Audio"), HORIZONTAL_ALIGNMENT_LEFT, _gutter() - 8 * EDSCALE, font_size, Color(1, 1, 1, 0.8));
	draw_string(font, Vector2(6 * EDSCALE, audio_top + 36 * EDSCALE), TTR("Beats (M)"), HORIZONTAL_ALIGNMENT_LEFT, _gutter() - 8 * EDSCALE, font_size, Color(1.0, 0.75, 0.3, 0.8));
	if (clips.is_empty()) {
		draw_string(font, Vector2(_gutter() + 8 * EDSCALE, video_top + 26 * EDSCALE), TTR("No clips yet: pick a shot above and press + Add Clip."), HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, Color(1, 1, 1, 0.45));
	}

	const real_t playhead = _time_to_x(time);
	if (playhead >= _gutter()) {
		draw_line(Vector2(playhead, 0), Vector2(playhead, size.y), Color(1.0, 0.35, 0.35), 1.5 * EDSCALE);
		const Vector<Vector2> head = { Vector2(playhead - 6 * EDSCALE, 0), Vector2(playhead + 6 * EDSCALE, 0), Vector2(playhead, 9 * EDSCALE) };
		draw_colored_polygon(head, Color(1.0, 0.35, 0.35));
	}
}

void StudioKimyaTracks::gui_input(const Ref<InputEvent> &p_event) {
	const real_t ruler = RULER * EDSCALE;
	const real_t audio_top = ruler + (VIDEO_TRACK + 6) * EDSCALE;
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid()) {
		const MouseButton index = button->get_button_index();
		const Point2 position = button->get_position();
		if (button->is_pressed() && (index == MouseButton::WHEEL_UP || index == MouseButton::WHEEL_DOWN)) {
			const bool up = index == MouseButton::WHEEL_UP;
			if (button->is_shift_pressed()) {
				view_start = MAX(0.0, view_start + (up ? -80.0 : 80.0) / pixels_per_second);
			} else { // Zoom about the mouse.
				const double under = _x_to_time(position.x);
				pixels_per_second = CLAMP(pixels_per_second * (up ? 1.2 : 1.0 / 1.2), 2.0, 600.0);
				view_start = MAX(0.0, under - (position.x - _gutter()) / (pixels_per_second * EDSCALE));
			}
			queue_redraw();
			accept_event();
			return;
		}
		if (index == MouseButton::MIDDLE) {
			drag = button->is_pressed() ? DRAG_PAN : DRAG_NONE;
			press_x = position.x;
			accept_event();
			return;
		}
		if (index != MouseButton::LEFT) {
			return;
		}
		if (!button->is_pressed()) {
			const DragMode finished = drag;
			drag = DRAG_NONE;
			Array clips = _clips();
			if (finished == DRAG_CLIP && drag_moved && selected_clip >= 0 && selected_clip < clips.size()) {
				int to = _drop_index(position.x);
				const Variant clip = clips[selected_clip];
				clips.remove_at(selected_clip);
				to -= to > selected_clip ? 1 : 0;
				clips.insert(to, clip);
				if (to != selected_clip) {
					selected_clip = to;
					_changed();
				}
			} else if (finished == DRAG_MARKER && drag_moved) {
				data["beat_markers"] = StudioKimyaSequence::normalize(data)["beat_markers"]; // Back in order.
				selected_marker = -1;
				_changed();
			}
			queue_redraw();
			accept_event();
			return;
		}
		grab_focus();
		accept_event();
		press_x = mouse_x = position.x;
		drag_moved = false;
		if (position.x < _gutter()) {
			return;
		}
		selected_marker = position.y >= audio_top || position.y < ruler ? _marker_at(position.x) : -1;
		if (selected_marker >= 0) {
			drag = DRAG_MARKER;
			selected_clip = -1;
			queue_redraw();
			return;
		}
		if (position.y >= ruler && position.y < audio_top) {
			int edge = 0;
			selected_clip = _clip_at(position.x, edge);
			if (selected_clip >= 0) {
				const Dictionary clip = _clips()[selected_clip];
				if (button->is_double_click()) {
					if (open_callback.is_valid()) {
						open_callback.call(clip.get("shot_path", String()));
					}
					return;
				}
				drag = edge < 0 ? DRAG_IN : (edge > 0 ? DRAG_OUT : DRAG_CLIP);
				drag_origin = edge < 0 ? double(clip["in_sec"]) : double(clip["out_sec"]);
				queue_redraw();
				return;
			}
		}
		drag = DRAG_PLAYHEAD;
		seek_callback.call(MAX(0.0, _x_to_time(position.x)));
		return;
	}
	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_null()) {
		return;
	}
	mouse_x = motion->get_position().x;
	if (drag == DRAG_NONE) {
		int edge = 0;
		const bool in_video = motion->get_position().y >= ruler && motion->get_position().y < audio_top;
		set_default_cursor_shape(in_video && _clip_at(mouse_x, edge) >= 0 && edge != 0 ? CURSOR_HSIZE : CURSOR_ARROW);
		return;
	}
	drag_moved = drag_moved || Math::abs(mouse_x - press_x) > 3 * EDSCALE;
	if (drag == DRAG_PLAYHEAD) {
		seek_callback.call(MAX(0.0, _x_to_time(mouse_x)));
	} else if (drag == DRAG_PAN) {
		view_start = MAX(0.0, view_start - motion->get_relative().x / (pixels_per_second * EDSCALE));
		queue_redraw();
	} else if (drag == DRAG_CLIP) {
		queue_redraw();
	} else if (drag_moved && (drag == DRAG_IN || drag == DRAG_OUT)) {
		_trim(mouse_x);
		_changed();
	} else if (drag_moved && drag == DRAG_MARKER) {
		Array markers = _markers();
		if (selected_marker >= 0 && selected_marker < markers.size()) {
			markers[selected_marker] = MAX(0.0, _x_to_time(mouse_x));
			_changed();
		}
	}
	accept_event();
}

StudioKimyaTracks::StudioKimyaTracks() {
	set_clip_contents(true);
	set_focus_mode(FOCUS_CLICK);
	set_h_size_flags(SIZE_EXPAND_FILL);
	set_v_size_flags(SIZE_EXPAND_FILL);
	set_custom_minimum_size(Size2(120, RULER + VIDEO_TRACK + AUDIO_TRACK + 8) * EDSCALE);
	set_tooltip_text(TTR("Drag clips to reorder, their edges to trim; double-click opens the shot. Click to move the playhead. Wheel zooms, Shift+wheel or middle-drag pans. M drops a beat marker; drag markers to move them; Delete removes the selected clip or marker."));
}

// ---------------------------------------------------------------------------------------------
// StudioKimyaTimelinePage.

void StudioKimyaTimelinePage::_load() {
	String error;
	const Dictionary fresh = StudioKimyaSequence::read(error);
	// Undo survives a reload that changes nothing (Save All, then back to this tab).
	if (!loaded || !(fresh == data)) {
		data = fresh;
		_reset_history();
	}
	loaded = true;
	status_label->set_text(error);
}

void StudioKimyaTimelinePage::_reset_history() {
	undo_stack.clear();
	redo_stack.clear();
	committed = data.duplicate(true);
	history_pending = false;
}

void StudioKimyaTimelinePage::_commit_history() {
	history_pending = false;
	if (data == committed) {
		return;
	}
	undo_stack.push_back(committed);
	if (undo_stack.size() > HISTORY_LIMIT) {
		undo_stack.remove_at(0);
	}
	redo_stack.clear();
	committed = data.duplicate(true);
}

void StudioKimyaTimelinePage::_restore(const Dictionary &p_data) {
	data = p_data.duplicate(true);
	committed = data.duplicate(true);
	tracks->set_data(data, fps);
	_refresh_fields();
	_load_audio();
	_set_dirty();
	history_pending = false; // _set_dirty() marks one; this state is already on the stack.
	_seek(MIN(time, _length()));
}

void StudioKimyaTimelinePage::_undo() {
	if (history_pending) {
		_commit_history();
	}
	if (undo_stack.is_empty()) {
		status_label->set_text(TTR("Nothing to undo."));
		return;
	}
	redo_stack.push_back(data.duplicate(true));
	const Dictionary previous = undo_stack[undo_stack.size() - 1];
	undo_stack.remove_at(undo_stack.size() - 1);
	_restore(previous);
	status_label->set_text(TTR("Undone."));
}

void StudioKimyaTimelinePage::_redo() {
	if (history_pending) {
		_commit_history();
	}
	if (redo_stack.is_empty()) {
		status_label->set_text(TTR("Nothing to redo."));
		return;
	}
	undo_stack.push_back(data.duplicate(true));
	const Dictionary next = redo_stack[redo_stack.size() - 1];
	redo_stack.remove_at(redo_stack.size() - 1);
	_restore(next);
	status_label->set_text(TTR("Redone."));
}

void StudioKimyaTimelinePage::_split_pressed() {
	String error;
	const int index = StudioKimyaSequence::split_clip(data, playing ? clock : time, error);
	if (index < 0) {
		status_label->set_text(error);
		return;
	}
	tracks->set_data(data, fps);
	_tracks_changed();
	status_label->set_text(vformat(TTR("Split into clips %d and %d."), index, index + 1));
}

void StudioKimyaTimelinePage::_refresh_view() {
	if (!loaded || !dirty) {
		_load(); // A project may have been initialized since, or the file changed outside.
	}
	String error;
	const Dictionary output = StudioKimyaProject::read_output(error);
	fps = MAX(1.0, double(output.get("fps", 12)));
	viewer_frame->set_ratio(MAX(double(output.get("width", 1920)), 1.0) / MAX(double(output.get("height", 1080)), 1.0));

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

	shots.clear(); // Saved edits on the Nodes page show.
	live_path = String();
	audio_loaded = String();
	_refresh_fields();
	_load_audio();
	tracks->set_data(data, fps);
	_seek(MIN(time, _length()));
}

void StudioKimyaTimelinePage::_refresh_fields() {
	updating = true;
	audio_edit->set_text(data.get("audio_path", String()));
	offset_spin->set_value_no_signal(data.get("audio_offset_sec", 0.0));
	bpm_spin->set_value_no_signal(data.get("bpm", 120.0));
	snap_check->set_pressed_no_signal(data.get("snap_to_beats", true));
	updating = false;
}

void StudioKimyaTimelinePage::_set_dirty() {
	history_pending = true; // Every edit passes here; it becomes an undo step once the mouse is up.
	if (dirty) {
		return;
	}
	dirty = true;
	if (dirty_callback.is_valid()) {
		dirty_callback.call();
	}
}

bool StudioKimyaTimelinePage::save_if_dirty(String &r_summary) {
	if (!dirty) {
		return true;
	}
	const String error = StudioKimyaSequence::write(data);
	if (!error.is_empty()) {
		EditorNode::get_singleton()->show_warning(error);
		return false;
	}
	dirty = false;
	r_summary = vformat(TTR("Saved %s."), StudioKimyaSequence::PATH);
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(StudioKimyaSequence::PATH);
	}
	if (dirty_callback.is_valid()) {
		dirty_callback.call();
	}
	return true;
}

void StudioKimyaTimelinePage::_tracks_changed() {
	_set_dirty();
	_seek(MIN(time, _length()));
}

// The imported resource, or for a file the editor hasn't imported, the file read directly.
static Ref<AudioStream> _load_stream(const String &p_path) {
	Ref<AudioStream> stream;
	if (ResourceLoader::exists(p_path, "AudioStream")) {
		stream = ResourceLoader::load(p_path, "AudioStream");
	}
	if ((stream.is_valid() && stream->get_length() > 0) || !FileAccess::exists(p_path)) {
		return stream;
	}
	const String extension = p_path.get_extension().to_lower();
	const String type = extension == "wav" ? "AudioStreamWAV" : (extension == "ogg" ? "AudioStreamOggVorbis" : (extension == "mp3" ? "AudioStreamMP3" : ""));
	// Each of the three has a static load_from_file(); calling it by name needs no module headers.
	MethodBind *method = type.is_empty() ? nullptr : ClassDB::get_method(type, "load_from_file");
	if (!method) {
		return stream;
	}
	const Variant path = p_path;
	const Variant options = Dictionary(); // Only WAV takes import options.
	const Variant *args[2] = { &path, &options };
	Callable::CallError error;
	const Ref<AudioStream> direct = method->call(nullptr, args, extension == "wav" ? 2 : 1, error);
	return direct.is_valid() ? direct : stream;
}

void StudioKimyaTimelinePage::_load_audio() {
	const String path = data.get("audio_path", String());
	if (path == audio_loaded) {
		return;
	}
	audio_loaded = path;
	player->stop();
	const Ref<AudioStream> stream = path.is_empty() ? Ref<AudioStream>() : _load_stream(path);
	player->set_stream(stream);
	audio_length = stream.is_valid() ? double(stream->get_length()) : 0.0;
	tracks->set_audio(stream.is_valid() && path.get_extension().to_lower() == "wav" ? _wav_peaks(path) : Vector<float>(), audio_length);
	if (!path.is_empty() && stream.is_null()) {
		status_label->set_text(vformat(TTR("Can't load %s as audio. Check that it's a .wav, .ogg or .mp3 file."), path));
	}
}

double StudioKimyaTimelinePage::_length() const {
	const double clips = StudioKimyaSequence::total_length(data);
	return clips > 0.0 ? clips : MAX(0.0, double(data.get("audio_offset_sec", 0.0)) + audio_length);
}

void StudioKimyaTimelinePage::_seek(double p_time) {
	const double length = _length();
	time = CLAMP(Math::floor(p_time * fps + 1e-6) / fps, 0.0, length);
	clock = time;
	if (playing) {
		player->stop(); // _sync_audio() starts it again at the new place.
	}
	_show_time();
}

void StudioKimyaTimelinePage::_scrub(double p_time) {
	const double before = time;
	_seek(p_time);
	if (playing || player->get_stream().is_null() || Math::is_equal_approx(before, time)) {
		return;
	}
	const double at = time - double(data.get("audio_offset_sec", 0.0));
	if (at >= 0.0 && (audio_length <= 0.0 || at < audio_length)) {
		player->play(at);
		scrub_left = 0.1;
	}
}

void StudioKimyaTimelinePage::_show_time() {
	tracks->set_time(time);
	const int frame = int(Math::floor(time * fps + 1e-6));
	time_label->set_text(vformat(TTR("Frame %d  |  %.2f s / %.2f s  |  %d fps"), frame, time, _length(), int(fps)));
	_apply_preview();
}

void StudioKimyaTimelinePage::_apply_preview() {
	double shot_time = 0.0;
	const int index = StudioKimyaSequence::resolve(data, time, shot_time);
	const Array clips = data.get("clips", Array());
	const String path = index >= 0 ? String(Dictionary(clips[index]).get("shot_path", String())) : String();

	if (path != live_path) {
		live_path = path;
		live_shot = Dictionary();
		String error;
		if (!path.is_empty()) {
			if (!shots.has(path)) {
				shots[path] = StudioKimyaGraph::read_shot(path, error);
			}
			live_shot = shots[path];
		}
		StudioKimyaGraph::Build fresh;
		if (!live_shot.is_empty()) {
			fresh = StudioKimyaGraph::build(live_shot);
		}
		live = StudioKimyaGraph::Build(); // Drop the old pointers before the viewport frees the old tree.
		viewport->set_prop(fresh.root);
		live = fresh;
		bool has_light = false;
		for (const KeyValue<String, Vector<Node3D *>> &E : live.nodes) {
			has_light = has_light || String(StudioKimyaGraph::find_node(live_shot, E.key).get("type", String())) == "light";
		}
		viewport->set_default_sun_enabled(!has_light);
		if (live.environment.is_valid()) {
			viewport->set_environment_override(live.environment);
		} else {
			viewport->clear_environment_override();
		}
		if (!path.is_empty()) {
			status_label->set_text(live_shot.is_empty() ? (error.is_empty() ? vformat(TTR("%s can't be read."), path) : error) : String(" | ").join(live.problems));
		}
	}

	if (live.root) {
		StudioKimyaGraph::apply(live_shot, live, shot_time, fps);
	}
	if (live.camera && live.camera->is_inside_tree()) {
		const Node3D *holder = live.camera->get_parent_node_3d();
		Transform3D view = holder->get_global_transform();
		view.basis.orthonormalize();
		viewport->set_camera_override(view, live.camera->get_fov());
	} else if (viewport->is_camera_overridden()) {
		viewport->clear_camera_override();
	}
	clip_label->set_text(index >= 0 ? vformat(TTR("Clip %d of %d: %s at %s s"), index + 1, clips.size(), path.get_file().get_basename(), String::num(shot_time, 2)) : TTR("No clips."));
}

// Keeps the music on the clock: started where the playhead is, restarted if it drifts.
void StudioKimyaTimelinePage::_sync_audio() {
	if (player->get_stream().is_null()) {
		return;
	}
	const double at = clock - double(data.get("audio_offset_sec", 0.0));
	// A length of 0 means unknown, which must not stop the music from starting.
	if (at < 0.0 || (audio_length > 0.0 && at >= audio_length)) {
		player->stop();
	} else if (!player->is_playing()) {
		player->play(at);
	}
}

void StudioKimyaTimelinePage::_play_pressed() {
	if (playing) {
		playing = false;
		player->stop();
	} else {
		if (_length() <= 0.0) {
			return;
		}
		if (time >= _length() - 1.0 / fps) {
			_seek(0.0);
		}
		playing = true;
		scrub_left = 0.0;
		player->stop(); // A scrub snippet, if one is sounding.
		_sync_audio();
	}
	play_button->set_text(playing ? TTR("Pause") : TTR("Play"));
}

void StudioKimyaTimelinePage::_stop_pressed() {
	playing = false;
	player->stop();
	play_button->set_text(TTR("Play"));
	_seek(0.0);
}

void StudioKimyaTimelinePage::_add_clip_pressed() {
	if (shot_option->get_selected() < 0) {
		status_label->set_text(TTR("No shots to add. Make one on the Nodes tab and save it."));
		return;
	}
	const String path = shot_option->get_item_metadata(shot_option->get_selected());
	String error;
	const Dictionary shot = StudioKimyaGraph::read_shot(path, error);
	if (shot.is_empty()) {
		status_label->set_text(error);
		return;
	}
	Array clips = data["clips"];
	Dictionary clip;
	clip["id"] = StudioKimyaSequence::make_clip_id(data);
	clip["shot_path"] = path;
	clip["in_sec"] = 0.0;
	clip["out_sec"] = MAX(double(shot.get("duration", 5.0)), StudioKimyaSequence::MIN_CLIP);
	// After the selected clip, else at the end.
	const int selected = tracks->get_selected_clip();
	if (selected >= 0 && selected < clips.size()) {
		clips.insert(selected + 1, clip);
	} else {
		clips.push_back(clip);
	}
	tracks->set_data(data, fps);
	_tracks_changed();
}

void StudioKimyaTimelinePage::_delete_pressed() {
	tracks->delete_selection();
}

void StudioKimyaTimelinePage::_marker_pressed() {
	Array markers = data["beat_markers"];
	markers.push_back(playing ? clock : time);
	data["beat_markers"] = StudioKimyaSequence::normalize(data)["beat_markers"];
	tracks->set_data(data, fps);
	_set_dirty();
}

void StudioKimyaTimelinePage::_grid_pressed() {
	const double offset = data.get("audio_offset_sec", 0.0);
	const double end = MAX(StudioKimyaSequence::total_length(data), offset + audio_length);
	if (end <= 0.0) {
		status_label->set_text(TTR("Add music or clips first, so the beat grid has a length."));
		return;
	}
	data["beat_markers"] = StudioKimyaSequence::make_beat_grid(data.get("bpm", 120.0), offset, end);
	tracks->set_data(data, fps);
	_set_dirty();
}

void StudioKimyaTimelinePage::_clear_markers_pressed() {
	data["beat_markers"] = Array();
	tracks->set_data(data, fps);
	_set_dirty();
}

void StudioKimyaTimelinePage::_choose_audio_pressed() {
	audio_dialog->popup_file_dialog();
}

void StudioKimyaTimelinePage::_audio_chosen(const String &p_path) {
	if (!updating && String(data.get("audio_path", String())) != p_path) {
		data["audio_path"] = p_path;
		_set_dirty();
		_refresh_fields();
		_load_audio();
		_seek(time);
	}
}

void StudioKimyaTimelinePage::_audio_submitted(const String &p_text) {
	_audio_chosen(p_text.strip_edges());
}

void StudioKimyaTimelinePage::_offset_changed(double p_value) {
	data["audio_offset_sec"] = p_value;
	tracks->set_data(data, fps);
	_set_dirty();
	_seek(time);
}

void StudioKimyaTimelinePage::_bpm_changed(double p_value) {
	data["bpm"] = p_value;
	_set_dirty();
}

void StudioKimyaTimelinePage::_snap_toggled(bool p_pressed) {
	data["snap_to_beats"] = p_pressed;
	_set_dirty();
}

void StudioKimyaTimelinePage::_open_shot(const String &p_path) {
	if (!FileAccess::exists(p_path)) {
		status_label->set_text(vformat(TTR("%s doesn't exist."), p_path));
		return;
	}
	if (open_shot_callback.is_valid()) {
		// Deferred: switching pages in the middle of this control's input would cut it short.
		open_shot_callback.call_deferred(p_path);
	}
}

void StudioKimyaTimelinePage::input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed() || !is_visible_in_tree() || key->is_alt_pressed()) {
		return;
	}
	Control *focus = get_viewport()->gui_get_focus_owner();
	if (Object::cast_to<LineEdit>(focus) || Object::cast_to<TextEdit>(focus) || Object::cast_to<SpinBox>(focus) || (focus && focus != this && !is_ancestor_of(focus))) {
		return;
	}
	const Key code = key->get_keycode();
	const bool command = key->is_command_or_control_pressed();
	const bool shift = key->is_shift_pressed();
	const bool undo = command && !shift && code == Key::Z;
	const bool redo = command && ((shift && code == Key::Z) || (!shift && code == Key::Y));
	const bool split = (command && !shift && code == Key::B) || (!command && !shift && code == Key::S);
	const bool plain = !command && (code == Key::M || code == Key::SPACE || code == Key::KEY_DELETE || code == Key::BACKSPACE);
	if (!undo && !redo && !split && !plain) {
		return;
	}
	get_viewport()->set_input_as_handled();
	if (key->is_echo()) {
		return;
	}
	if (undo) {
		_undo();
	} else if (redo) {
		_redo();
	} else if (split) {
		_split_pressed();
	} else if (code == Key::M) {
		_marker_pressed();
	} else if (code == Key::SPACE) {
		_play_pressed();
	} else {
		_delete_pressed();
	}
}

void StudioKimyaTimelinePage::_notification(int p_what) {
	if (p_what == NOTIFICATION_VISIBILITY_CHANGED) {
		if (is_visible_in_tree()) {
			_refresh_view();
		} else if (playing) {
			_play_pressed(); // Pause, so the music doesn't play on behind another tab.
		}
	} else if (p_what == NOTIFICATION_PROCESS && is_visible_in_tree()) {
		if (history_pending && !Input::get_singleton()->is_mouse_button_pressed(MouseButton::LEFT)) {
			_commit_history(); // A whole drag is one undo step.
		}
		const int generation = StudioKimyaVideo::poll();
		if (generation != video_generation) {
			video_generation = generation;
			live_path = String(); // Rebuild: a converted video can be shown now.
			_apply_preview();
		}
		if (!playing) {
			if (scrub_left > 0.0) {
				scrub_left -= get_process_delta_time();
				if (scrub_left <= 0.0) {
					player->stop();
				}
			}
			return;
		}
		clock += get_process_delta_time();
		if (player->is_playing()) {
			const double heard = double(data.get("audio_offset_sec", 0.0)) + player->get_playback_position();
			if (Math::abs(heard - clock) > 0.08) {
				clock = heard; // The music is what you sync to.
			}
		}
		if (clock >= _length()) {
			_stop_pressed();
			return;
		}
		_sync_audio();
		const double frame_time = Math::floor(clock * fps + 1e-6) / fps;
		if (!Math::is_equal_approx(frame_time, time)) {
			time = frame_time;
			_show_time();
		}
	}
}

static Button *_button(Control *p_parent, const String &p_text, const String &p_tooltip, const Callable &p_callback) {
	Button *button = memnew(Button);
	button->set_text(p_text);
	button->set_tooltip_text(p_tooltip);
	button->connect(SceneStringName(pressed), p_callback);
	p_parent->add_child(button);
	return button;
}

static Label *_label(Control *p_parent, const String &p_text) {
	Label *label = memnew(Label);
	label->set_text(p_text);
	p_parent->add_child(label);
	return label;
}

StudioKimyaTimelinePage::StudioKimyaTimelinePage() {
	set_v_size_flags(SIZE_EXPAND_FILL);
	data = StudioKimyaSequence::get_default();

	HFlowContainer *toolbar = memnew(HFlowContainer);
	add_child(toolbar);
	play_button = _button(toolbar, TTR("Play"), TTR("Play / Pause (Space)."), callable_mp(this, &StudioKimyaTimelinePage::_play_pressed));
	_button(toolbar, TTR("Stop"), TTR("Back to the start."), callable_mp(this, &StudioKimyaTimelinePage::_stop_pressed));
	time_label = _label(toolbar, String());
	time_label->set_custom_minimum_size(Size2(230, 0) * EDSCALE);
	toolbar->add_child(memnew(VSeparator));
	_label(toolbar, TTR("Shot:"));
	shot_option = memnew(OptionButton);
	shot_option->set_custom_minimum_size(Size2(140, 0) * EDSCALE);
	shot_option->set_tooltip_text(TTR("The saved shots in res://shots."));
	toolbar->add_child(shot_option);
	_button(toolbar, TTR("+ Add Clip"), TTR("Add this shot after the selected clip, or at the end."), callable_mp(this, &StudioKimyaTimelinePage::_add_clip_pressed));
	_button(toolbar, TTR("Delete"), TTR("Remove the selected clip or beat marker (Delete)."), callable_mp(this, &StudioKimyaTimelinePage::_delete_pressed));
	_button(toolbar, TTR("Split at Playhead"), TTR("Split the clip under the playhead in two (S or Ctrl+B). The shot file isn't changed."), callable_mp(this, &StudioKimyaTimelinePage::_split_pressed));
	_button(toolbar, TTR("+ Marker"), TTR("A beat marker at the playhead (M)."), callable_mp(this, &StudioKimyaTimelinePage::_marker_pressed));
	status_label = memnew(Label);
	status_label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	status_label->set_mouse_filter(MOUSE_FILTER_PASS);
	status_label->add_theme_color_override(SceneStringName(font_color), Color(1.0, 0.8, 0.45));
	add_child(status_label);

	// Preview and settings on top, the tracks across the bottom.
	VSplitContainer *main_split = memnew(VSplitContainer);
	main_split->set_v_size_flags(SIZE_EXPAND_FILL);
	add_child(main_split);
	HSplitContainer *upper = memnew(HSplitContainer);
	upper->set_v_size_flags(SIZE_EXPAND_FILL);
	upper->set_stretch_ratio(0.65);
	main_split->add_child(upper);

	viewer_frame = memnew(AspectRatioContainer);
	viewer_frame->set_ratio(16.0 / 9.0);
	viewer_frame->set_h_size_flags(SIZE_EXPAND_FILL);
	viewer_frame->set_stretch_ratio(0.75);
	upper->add_child(viewer_frame);
	viewport = memnew(StudioPropViewport);
	viewport->set_h_size_flags(SIZE_EXPAND_FILL);
	viewport->set_v_size_flags(SIZE_EXPAND_FILL);
	viewport->set_grid_visible(false);
	viewport->set_navigation_enabled(false);
	viewer_frame->add_child(viewport);

	ScrollContainer *side_scroll = memnew(ScrollContainer);
	side_scroll->set_h_size_flags(SIZE_EXPAND_FILL);
	side_scroll->set_stretch_ratio(0.25);
	side_scroll->set_custom_minimum_size(Size2(140, 0) * EDSCALE);
	upper->add_child(side_scroll);
	VBoxContainer *side = memnew(VBoxContainer);
	side->set_h_size_flags(SIZE_EXPAND_FILL);
	side_scroll->add_child(side);
	clip_label = _label(side, String());
	clip_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	side->add_child(memnew(HSeparator));
	_label(side, TTR("Music"));
	audio_edit = memnew(LineEdit);
	audio_edit->set_placeholder(TTR("res://music/song.wav"));
	audio_edit->set_tooltip_text(TTR("A .wav, .ogg or .mp3 in the project. Press Enter to apply."));
	audio_edit->connect("text_submitted", callable_mp(this, &StudioKimyaTimelinePage::_audio_submitted));
	side->add_child(audio_edit);
	_button(side, TTR("Choose Music..."), TTR("Pick the master music track."), callable_mp(this, &StudioKimyaTimelinePage::_choose_audio_pressed));
	_label(side, TTR("Music starts at (s):"));
	offset_spin = memnew(SpinBox);
	offset_spin->set_min(-3600);
	offset_spin->set_max(3600);
	offset_spin->set_step(0.001);
	offset_spin->set_tooltip_text(TTR("Where the file begins on the timeline. Negative skips into the file."));
	offset_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioKimyaTimelinePage::_offset_changed));
	side->add_child(offset_spin);
	side->add_child(memnew(HSeparator));
	_label(side, TTR("BPM:"));
	bpm_spin = memnew(SpinBox);
	bpm_spin->set_min(1);
	bpm_spin->set_max(999);
	bpm_spin->set_step(0.01);
	bpm_spin->set_value_no_signal(120.0);
	bpm_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioKimyaTimelinePage::_bpm_changed));
	side->add_child(bpm_spin);
	_button(side, TTR("Make Beat Grid"), TTR("Replaces the markers with one per beat, starting where the music starts."), callable_mp(this, &StudioKimyaTimelinePage::_grid_pressed));
	_button(side, TTR("Clear Markers"), TTR("Remove every beat marker."), callable_mp(this, &StudioKimyaTimelinePage::_clear_markers_pressed));
	snap_check = memnew(CheckBox);
	snap_check->set_text(TTR("Snap to Beats"));
	snap_check->set_pressed_no_signal(true);
	snap_check->set_tooltip_text(TTR("Trimming lands a clip's end on a nearby beat marker."));
	snap_check->connect(SceneStringName(toggled), callable_mp(this, &StudioKimyaTimelinePage::_snap_toggled));
	side->add_child(snap_check);

	tracks = memnew(StudioKimyaTracks);
	tracks->set_stretch_ratio(0.35);
	tracks->set_callbacks(callable_mp(this, &StudioKimyaTimelinePage::_scrub), callable_mp(this, &StudioKimyaTimelinePage::_tracks_changed), callable_mp(this, &StudioKimyaTimelinePage::_open_shot));
	main_split->add_child(tracks);

	player = memnew(AudioStreamPlayer);
	add_child(player);
	audio_dialog = memnew(EditorFileDialog);
	audio_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_FILE);
	audio_dialog->set_access(FileDialog::ACCESS_RESOURCES);
	audio_dialog->add_filter("*.wav, *.ogg, *.mp3", TTR("Audio"));
	audio_dialog->set_title(TTR("Choose the Music"));
	audio_dialog->connect("file_selected", callable_mp(this, &StudioKimyaTimelinePage::_audio_chosen));
	add_child(audio_dialog);

	set_process(true);
	set_process_input(true);
}
