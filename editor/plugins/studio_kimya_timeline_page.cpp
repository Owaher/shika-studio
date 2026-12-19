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
#include "core/object/callable_mp.h"
#include "editor/editor_string_names.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/plugins/studio_drag_number.h"
#include "editor/plugins/studio_kimya_clip_inspector.h"
#include "editor/plugins/studio_kimya_compositor.h"
#include "editor/plugins/studio_editor_plugin.h" // StudioUI.
#include "editor/plugins/studio_kimya_dock.h"
#include "editor/plugins/studio_kimya_project.h"
#include "editor/plugins/studio_theme.h"
#include "editor/themes/editor_scale.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/node_3d.h"
#include "scene/gui/aspect_ratio_container.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/color_rect.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/popup.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/separator.h"
#include "scene/gui/slider.h"
#include "scene/gui/split_container.h"
#include "scene/gui/text_edit.h"
#include "scene/gui/texture_rect.h"
#include "scene/main/viewport.h"

static constexpr int GUTTER = 150;
static constexpr int RULER = 22;
static constexpr int VIDEO_ROW = 40;
static constexpr int AUDIO_ROW = 44;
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

Array StudioKimyaTracks::_tracks() const {
	return data.get("tracks", Array());
}

Array StudioKimyaTracks::_markers() const {
	return data.get("beat_markers", Array());
}

Vector<Dictionary> StudioKimyaTracks::_rows() const {
	Vector<Dictionary> rows;
	const Array all = _tracks();
	for (const char *type : { "video", "audio" }) {
		for (int i = 0; i < all.size(); i++) {
			const Dictionary track = all[i];
			if (String(track.get("type", String())) == type) {
				rows.push_back(track);
			}
		}
	}
	return rows;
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

real_t StudioKimyaTracks::_row_height(const Dictionary &p_track) const {
	return (String(p_track.get("type", String())) == "video" ? VIDEO_ROW : AUDIO_ROW) * EDSCALE;
}

real_t StudioKimyaTracks::_row_top(const String &p_track_id) const {
	real_t top = RULER * EDSCALE - scroll;
	for (const Dictionary &track : _rows()) {
		if (String(track["id"]) == p_track_id) {
			break;
		}
		top += _row_height(track);
	}
	return top;
}

String StudioKimyaTracks::_track_at(real_t p_y) const {
	if (p_y < RULER * EDSCALE) {
		return String();
	}
	real_t top = RULER * EDSCALE - scroll;
	for (const Dictionary &track : _rows()) {
		const real_t height = _row_height(track);
		if (p_y >= top && p_y < top + height) {
			return track["id"];
		}
		top += height;
	}
	return String();
}

String StudioKimyaTracks::_clip_at(const Point2 &p_position, int &r_edge) const {
	r_edge = 0;
	const String track = _track_at(p_position.y);
	const Array clips = _clips();
	for (int i = 0; i < clips.size(); i++) {
		const Dictionary clip = clips[i];
		if (track.is_empty() || String(clip.get("track", String())) != track || StudioKimyaSequence::is_locked(data, track)) {
			continue;
		}
		const real_t left = _time_to_x(clip.get("start_sec", 0.0));
		const real_t right = _time_to_x(StudioKimyaSequence::clip_end(clip));
		if (p_position.x >= left && p_position.x < right) {
			const real_t grab = MIN(real_t(EDGE * EDSCALE), (right - left) / 3);
			r_edge = p_position.x < left + grab ? -1 : (p_position.x >= right - grab ? 1 : 0);
			return clip.get("id", String());
		}
	}
	return String();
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

Rect2 StudioKimyaTracks::_flag_rect(const String &p_track_id, int p_flag) const {
	return Rect2(_gutter() - (67 - 22 * p_flag) * EDSCALE, _row_top(p_track_id) + 5 * EDSCALE, 19 * EDSCALE, 17 * EDSCALE);
}

double StudioKimyaTracks::_snap(double p_time, const PackedStringArray &p_exclude) const {
	const double frame = MAX(0.0, Math::round(p_time * fps) / fps);
	if (!bool(data.get("snapping", true))) {
		return frame;
	}
	double best = SNAP_PIXELS / pixels_per_second;
	double result = -1.0;
	const auto offer = [&](double p_candidate) {
		if (Math::abs(p_candidate - p_time) <= best) {
			best = Math::abs(p_candidate - p_time);
			result = p_candidate;
		}
	};
	offer(0.0);
	offer(time);
	const Array clips = _clips();
	for (int i = 0; i < clips.size(); i++) {
		const Dictionary clip = clips[i];
		if (!p_exclude.has(clip.get("id", String()))) {
			offer(clip.get("start_sec", 0.0));
			offer(StudioKimyaSequence::clip_end(clip));
		}
	}
	if (bool(data.get("snap_to_beats", true))) {
		const Array markers = _markers();
		for (int i = 0; i < markers.size(); i++) {
			offer(markers[i]);
		}
	}
	return result >= 0.0 ? result : frame;
}

PackedStringArray StudioKimyaTracks::_with_links(const PackedStringArray &p_ids) const {
	PackedStringArray all;
	for (const String &id : p_ids) {
		PackedStringArray group;
		if (linked) {
			group = StudioKimyaSequence::linked_clips(data, id);
		} else if (StudioKimyaSequence::find_clip(data, id) >= 0) {
			group.push_back(id);
		}
		for (const String &other : group) {
			if (!all.has(other)) {
				all.push_back(other);
			}
		}
	}
	return all;
}

bool StudioKimyaTracks::_any_locked(const PackedStringArray &p_ids) const {
	const Array clips = _clips();
	for (const String &id : p_ids) {
		const int index = StudioKimyaSequence::find_clip(data, id);
		if (index >= 0 && StudioKimyaSequence::is_locked(data, Dictionary(clips[index]).get("track", String()))) {
			return true;
		}
	}
	return false;
}

Rect2 StudioKimyaTracks::_marquee_rect() const {
	return Rect2(press, mouse - press).abs();
}

void StudioKimyaTracks::_move_targets(double &r_shift, HashMap<String, String> &r_tracks) const {
	r_shift = 0.0;
	r_tracks.clear();
	if (!originals.has(selected_clip)) {
		return;
	}
	const Dictionary primary = originals[selected_clip];
	PackedStringArray moving;
	double earliest = 1e18;
	for (const KeyValue<String, Dictionary> &E : originals) {
		moving.push_back(E.key);
		earliest = MIN(earliest, double(E.value.get("start_sec", 0.0)));
		r_tracks[E.key] = E.value.get("track", String());
	}
	const double from = primary.get("start_sec", 0.0);
	const double raw = from + (mouse.x - press.x) / (pixels_per_second * EDSCALE);
	const double length = StudioKimyaSequence::clip_length(primary);
	// Either end may snap to an edge or a beat; a plain whole frame doesn't count.
	const double by_start = _snap(raw, moving);
	const double by_end = _snap(raw + length, moving) - length;
	const bool start_snapped = !Math::is_equal_approx(by_start, MAX(0.0, Math::round(raw * fps) / fps));
	const bool end_snapped = !Math::is_equal_approx(by_end + length, MAX(0.0, Math::round((raw + length) * fps) / fps));
	const double target = end_snapped && (!start_snapped || Math::abs(by_end - raw) < Math::abs(by_start - raw)) ? by_end : by_start;
	r_shift = MAX(target - from, -earliest);

	// Clips of the grabbed one's type move up or down with it, when every one has somewhere to go.
	const String type = StudioKimyaSequence::track_type_for(primary.get("kind", "shot"));
	PackedStringArray lanes;
	for (const Dictionary &track : _rows()) {
		if (String(track["type"]) == type) {
			lanes.push_back(track["id"]);
		}
	}
	const int hovered = lanes.find(_track_at(mouse.y));
	const int home = lanes.find(primary.get("track", String()));
	if (hovered < 0 || home < 0 || hovered == home) {
		return;
	}
	HashMap<String, String> moved(r_tracks);
	for (const KeyValue<String, Dictionary> &E : originals) {
		if (StudioKimyaSequence::track_type_for(E.value.get("kind", "shot")) != type) {
			continue;
		}
		const int at = lanes.find(E.value.get("track", String())) + hovered - home;
		if (at < 0 || at >= lanes.size() || StudioKimyaSequence::is_locked(data, lanes[at])) {
			return;
		}
		moved[E.key] = lanes[at];
	}
	r_tracks = moved;
}

// Trimming moves one edge of the grabbed clip and of its link partners that share that edge.
void StudioKimyaTracks::_trim() {
	if (!originals.has(selected_clip)) {
		return;
	}
	const Dictionary primary = originals[selected_clip];
	const bool left = drag == DRAG_IN;
	const double edge = left ? double(primary.get("start_sec", 0.0)) : StudioKimyaSequence::clip_end(primary);
	PackedStringArray ids;
	for (const KeyValue<String, Dictionary> &E : originals) {
		ids.push_back(E.key);
	}
	double moved = _snap(edge + (mouse.x - press.x) / (pixels_per_second * EDSCALE), ids) - edge;
	for (const KeyValue<String, Dictionary> &E : originals) {
		const Dictionary &original = E.value;
		const String kind = original.get("kind", "shot");
		const double start = original.get("start_sec", 0.0);
		const double in = original.get("in_sec", 0.0);
		const double length = StudioKimyaSequence::clip_length(original);
		if (left) {
			const double lowest = kind == "image" ? -start : -MIN(start, in); // A still has no first frame.
			moved = CLAMP(moved, lowest, length - StudioKimyaSequence::MIN_CLIP);
		} else {
			moved = MAX(moved, StudioKimyaSequence::MIN_CLIP - length);
			const double source = original.get("source_sec", 0.0); // A file can't play past its end.
			if (source > 0.0) {
				moved = MIN(moved, MAX(source - in - length, 0.0));
			}
		}
	}
	const Array clips = _clips();
	for (const KeyValue<String, Dictionary> &E : originals) {
		const int index = StudioKimyaSequence::find_clip(data, E.key);
		if (index < 0) {
			continue;
		}
		Dictionary clip = clips[index];
		const Dictionary &original = E.value;
		const double in = original.get("in_sec", 0.0);
		const double out = original.get("out_sec", 0.0);
		if (!left) {
			clip["out_sec"] = out + moved;
			continue;
		}
		clip["start_sec"] = double(original.get("start_sec", 0.0)) + moved;
		double new_in = in + moved;
		double new_out = out;
		if (original.has("keys")) {
			clip["keys"] = Dictionary(original["keys"]).duplicate(true);
		}
		if (new_in < 0.0) { // An image grown leftwards: its own time starts earlier, so the keys move with it.
			const double shift = -new_in;
			new_in = 0.0;
			new_out += shift;
			const Dictionary keys = clip.get("keys", Dictionary());
			const Array names = keys.keys();
			for (int n = 0; n < names.size(); n++) {
				const Array list = keys[names[n]];
				for (int k = 0; k < list.size(); k++) {
					Dictionary key = list[k];
					key["t"] = double(key.get("t", 0.0)) + shift;
				}
			}
		}
		clip["in_sec"] = new_in;
		clip["out_sec"] = new_out;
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
	selected_marker = MIN(selected_marker, int(_markers().size()) - 1);
	PackedStringArray kept;
	for (const String &id : selection) {
		if (StudioKimyaSequence::find_clip(data, id) >= 0) {
			kept.push_back(id);
		}
	}
	selection = kept;
	if (!selection.has(selected_clip)) {
		selected_clip = selection.is_empty() ? String() : selection[0];
	}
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

void StudioKimyaTracks::select_clip(const String &p_id) {
	PackedStringArray ids;
	if (!p_id.is_empty()) {
		ids.push_back(p_id);
	}
	set_selection(_with_links(ids));
	selected_clip = StudioKimyaSequence::find_clip(data, p_id) >= 0 ? p_id : String();
}

void StudioKimyaTracks::set_selection(const PackedStringArray &p_ids) {
	selection = p_ids;
	selected_clip = selection.is_empty() ? String() : selection[0];
	selected_marker = -1;
	const int index = StudioKimyaSequence::find_clip(data, selected_clip);
	if (index >= 0) {
		selected_track = Dictionary(_clips()[index]).get("track", String());
	}
	queue_redraw();
}

void StudioKimyaTracks::set_blade(bool p_blade) {
	blade = p_blade;
	set_default_cursor_shape(blade ? CURSOR_CROSS : CURSOR_ARROW);
}

void StudioKimyaTracks::locate(const Point2 &p_global, double &r_time, String &r_track) const {
	const Point2 local = p_global - get_global_position();
	r_time = -1.0;
	r_track = String();
	if (Rect2(Point2(), get_size()).has_point(local) && local.x >= _gutter()) {
		r_time = _snap(_x_to_time(local.x), PackedStringArray());
		r_track = _track_at(local.y);
	}
}

bool StudioKimyaTracks::delete_selection() {
	Array markers = _markers();
	Array clips = _clips();
	const PackedStringArray ids = _with_links(selection);
	if (selected_marker >= 0 && selected_marker < markers.size()) {
		markers.remove_at(selected_marker);
		selected_marker = -1;
	} else if (!ids.is_empty() && !_any_locked(ids)) {
		for (const String &id : ids) {
			const int index = StudioKimyaSequence::find_clip(data, id);
			if (index >= 0) {
				clips.remove_at(index);
			}
		}
		selection.clear();
		selected_clip = String();
	} else {
		return false;
	}
	_changed();
	return true;
}

void StudioKimyaTracks::set_callbacks(const Callable &p_seek, const Callable &p_changed, const Callable &p_open, const Callable &p_menu, const Callable &p_resized, const Callable &p_rename) {
	seek_callback = p_seek;
	changed_callback = p_changed;
	open_callback = p_open;
	menu_callback = p_menu;
	resized_callback = p_resized;
	rename_callback = p_rename;
}

void StudioKimyaTracks::_draw_clip(const Dictionary &p_clip, const Rect2 &p_box, bool p_selected, const Ref<Font> &p_font, int p_font_size) {
	const String kind = p_clip.get("kind", "shot");
	const String path = p_clip.get("path", String());
	const Color color = kind == "shot" ? Color(0.24, 0.34, 0.55) : (kind == "video" ? Color(0.17, 0.43, 0.45) : (kind == "image" ? Color(0.42, 0.3, 0.5) : Color(0.17, 0.32, 0.24)));
	draw_rect(p_box, p_selected ? color.lightened(0.25) : color);
	if (kind == "audio") {
		const double source = p_clip.get("source_sec", 0.0);
		const double in = p_clip.get("in_sec", 0.0);
		const Vector<float> *wave = peaks.getptr(path);
		const real_t middle = p_box.position.y + p_box.size.y * 0.5;
		for (real_t x = MAX(_gutter(), p_box.position.x); x < MIN(get_size().x, p_box.get_end().x); x += 2 * EDSCALE) {
			const double at = in + (x - p_box.position.x) / (pixels_per_second * EDSCALE);
			float level = 0.0f;
			if (wave && !wave->is_empty() && source > 0.0) {
				level = (*wave)[CLAMP(int(at / source * wave->size()), 0, wave->size() - 1)];
			} else {
				level = 0.25f + 0.2f * float(Math::sin(Math::floor(at * 8.0) * 12.9898)); // Placeholder bars, not the sound.
			}
			const real_t half = MAX(real_t(0.5), real_t(level) * p_box.size.y * 0.45f);
			draw_line(Vector2(x, middle - half), Vector2(x, middle + half), Color(0.45, 0.85, 0.6, 0.75), 1.4 * EDSCALE);
		}
	}
	draw_rect(p_box, p_selected ? Color(1, 1, 1) : Color(1, 1, 1, 0.25), false);
	if (!String(p_clip.get("link_id", String())).is_empty() && p_box.size.x > 26 * EDSCALE) {
		// Two chain rings.
		const Vector2 at(p_box.get_end().x - 13 * EDSCALE, p_box.position.y + 8 * EDSCALE);
		draw_arc(at, 3.5 * EDSCALE, 0, Math::TAU, 12, Color(1, 1, 1, 0.8), 1.2 * EDSCALE);
		draw_arc(at + Vector2(5 * EDSCALE, 0), 3.5 * EDSCALE, 0, Math::TAU, 12, Color(1, 1, 1, 0.8), 1.2 * EDSCALE);
	}
	const real_t left = MAX(p_box.position.x, _gutter()); // The name stays readable when the start is scrolled off.
	const real_t width = p_box.get_end().x - left - 8 * EDSCALE;
	if (width > 12 * EDSCALE) {
		draw_string(p_font, Vector2(left + 4 * EDSCALE, p_box.position.y + 13 * EDSCALE), path.get_file().get_basename(), HORIZONTAL_ALIGNMENT_LEFT, width, p_font_size, Color(1, 1, 1));
		draw_string(p_font, Vector2(left + 4 * EDSCALE, p_box.position.y + 27 * EDSCALE), vformat("%s - %s s", String::num(p_clip.get("in_sec", 0.0), 2), String::num(p_clip.get("out_sec", 0.0), 2)), HORIZONTAL_ALIGNMENT_LEFT, width, p_font_size, Color(1, 1, 1, 0.65));
	}
}

void StudioKimyaTracks::_notification(int p_what) {
	if (p_what != NOTIFICATION_DRAW) {
		return;
	}
	const Size2 size = get_size();
	const real_t ruler = RULER * EDSCALE;
	const Ref<Font> font = get_theme_font(SNAME("font"), SNAME("Label"));
	const int font_size = MAX(8, get_theme_font_size(SNAME("font_size"), SNAME("Label")) - 2);
	draw_rect(Rect2(Point2(), size), Color(0.09, 0.1, 0.12));

	const Vector<Dictionary> rows = _rows();
	const Array clips = _clips();
	const bool moving = drag == DRAG_CLIP && drag_moved;
	real_t top = ruler - scroll;
	for (const Dictionary &track : rows) {
		const String id = track["id"];
		const real_t height = _row_height(track);
		draw_rect(Rect2(0, top + 1, size.x, height - 2), String(track["type"]) == "video" ? Color(0.11, 0.13, 0.17) : Color(0.11, 0.14, 0.13));
		for (int i = 0; i < clips.size(); i++) {
			const Dictionary clip = clips[i];
			if (String(clip.get("track", String())) != id || (moving && originals.has(clip.get("id", String())))) {
				continue;
			}
			const real_t left = _time_to_x(clip.get("start_sec", 0.0));
			const real_t width = _time_to_x(StudioKimyaSequence::clip_end(clip)) - left;
			_draw_clip(clip, Rect2(left, top + 3 * EDSCALE, MAX(width - 1, real_t(2)), height - 6 * EDSCALE), selection.has(clip.get("id", String())), font, font_size);
		}
		if (!StudioKimyaSequence::is_audible(data, id)) {
			draw_rect(Rect2(_gutter(), top + 1, size.x, height - 2), Color(0, 0, 0, 0.45));
		}
		if (bool(track.get("lock", false))) {
			for (real_t x = _gutter(); x < size.x; x += 14 * EDSCALE) {
				draw_line(Vector2(x, top + height - 2), Vector2(x + 10 * EDSCALE, top + 2), Color(1, 1, 1, 0.12), EDSCALE);
			}
		}
		top += height;
	}
	if (moving) {
		double shift = 0.0;
		HashMap<String, String> targets;
		_move_targets(shift, targets);
		for (const KeyValue<String, Dictionary> &E : originals) {
			const Dictionary &original = E.value;
			const real_t height = (String(original.get("kind", "shot")) == "audio" ? AUDIO_ROW : VIDEO_ROW) * EDSCALE - 6 * EDSCALE;
			const Rect2 box(_time_to_x(double(original.get("start_sec", 0.0)) + shift), _row_top(targets[E.key]) + 3 * EDSCALE, MAX(real_t(StudioKimyaSequence::clip_length(original) * pixels_per_second * EDSCALE), real_t(2)), height);
			_draw_clip(original, box, true, font, font_size);
			draw_rect(box, Color(1.0, 0.85, 0.2), false, 2 * EDSCALE);
		}
	}
	if (drag == DRAG_MARQUEE && drag_moved) {
		draw_rect(_marquee_rect(), Color(0.45, 0.65, 1.0, 0.18));
		draw_rect(_marquee_rect(), Color(0.45, 0.65, 1.0, 0.9), false, EDSCALE);
	}

	// Track headers cover whatever scrolled under them.
	draw_rect(Rect2(0, ruler, _gutter(), size.y - ruler), Color(0.13, 0.14, 0.17));
	for (const Dictionary &track : rows) {
		const String id = track["id"];
		const real_t y = _row_top(id);
		if (id == selected_track) {
			draw_rect(Rect2(0, y + 1, 3 * EDSCALE, _row_height(track) - 2), Color(0.45, 0.65, 1.0));
		}
		draw_string(font, Vector2(8 * EDSCALE, y + 18 * EDSCALE), String(track.get("name", id)), HORIZONTAL_ALIGNMENT_LEFT, _gutter() - 80 * EDSCALE, font_size, Color(1, 1, 1, 0.85));
		static const char *keys[] = { "mute", "solo", "lock" };
		static const char *letters[] = { "M", "S", "L" };
		const Color lit[] = { Color(0.8, 0.3, 0.3), Color(0.85, 0.7, 0.2), Color(0.35, 0.55, 0.85) };
		for (int flag = 0; flag < 3; flag++) {
			const Rect2 box = _flag_rect(id, flag);
			draw_rect(box, bool(track.get(keys[flag], false)) ? lit[flag] : Color(1, 1, 1, 0.1));
			draw_string(font, Vector2(box.position.x + 5 * EDSCALE, box.position.y + 13 * EDSCALE), letters[flag], HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, Color(1, 1, 1));
		}
		draw_line(Vector2(0, y + _row_height(track)), Vector2(size.x, y + _row_height(track)), Color(1, 1, 1, 0.08));
	}

	// Ruler: a labelled tick every so many seconds, and the beat markers.
	draw_rect(Rect2(0, 0, size.x, ruler), Color(0.14, 0.15, 0.18));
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
		if (x < _gutter()) {
			continue;
		}
		draw_line(Vector2(x, ruler - 8 * EDSCALE), Vector2(x, size.y), Color(1, 1, 1, 0.08));
		draw_string(get_theme_font(SNAME("source"), EditorStringName(EditorFonts)), Vector2(x + 2 * EDSCALE, 11 * EDSCALE), vformat("%d:%02d", int(t) / 60, int(t) % 60), HORIZONTAL_ALIGNMENT_LEFT, -1, StudioTheme::value_font_size(), StudioTheme::value_color());
	}
	const Array markers = _markers();
	for (int i = 0; i < markers.size(); i++) {
		const real_t x = _time_to_x(markers[i]);
		if (x < _gutter() || x > size.x) {
			continue;
		}
		const Color color = i == selected_marker ? Color(1, 1, 1) : Color(1.0, 0.75, 0.3, 0.8);
		draw_line(Vector2(x, ruler), Vector2(x, size.y), Color(color, 0.25));
		const Vector<Vector2> head = { Vector2(x - 4 * EDSCALE, ruler - 7 * EDSCALE), Vector2(x + 4 * EDSCALE, ruler - 7 * EDSCALE), Vector2(x, ruler) };
		draw_colored_polygon(head, color);
	}
	draw_string(font, Vector2(8 * EDSCALE, 14 * EDSCALE), String::utf8("▸ ") + TTR("Beats"), HORIZONTAL_ALIGNMENT_LEFT, _gutter() - 10 * EDSCALE, font_size, Color(1.0, 0.75, 0.3, 0.8));
	if (clips.is_empty() && !rows.is_empty()) {
		draw_string(font, Vector2(_gutter() + 8 * EDSCALE, _row_top(rows[0]["id"]) + 24 * EDSCALE), TTR("No clips yet: press + Add Clip or + New Shot Clip, or drop files here."), HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, Color(1, 1, 1, 0.45));
	}

	// The headers and the lanes are zones of their own.
	draw_rect(Rect2(0, 0, _gutter(), size.y), Color(1, 1, 1, 0.16), false, EDSCALE);
	draw_rect(Rect2(_gutter(), 0, size.x - _gutter(), size.y), Color(1, 1, 1, 0.16), false, EDSCALE);

	const real_t playhead = _time_to_x(time);
	if (playhead >= _gutter()) {
		draw_line(Vector2(playhead, 0), Vector2(playhead, size.y), Color(1.0, 0.35, 0.35), 1.5 * EDSCALE);
		const Vector<Vector2> head = { Vector2(playhead - 6 * EDSCALE, 0), Vector2(playhead + 6 * EDSCALE, 0), Vector2(playhead, 9 * EDSCALE) };
		draw_colored_polygon(head, Color(1.0, 0.35, 0.35));
	}
}

void StudioKimyaTracks::gui_input(const Ref<InputEvent> &p_event) {
	const real_t ruler = RULER * EDSCALE;
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid()) {
		const MouseButton index = button->get_button_index();
		const Point2 position = button->get_position();
		if (button->is_pressed() && (index == MouseButton::WHEEL_UP || index == MouseButton::WHEEL_DOWN)) {
			const bool up = index == MouseButton::WHEEL_UP;
			if (position.x < _gutter()) { // Over the headers: up and down through the tracks.
				real_t height = 0.0;
				for (const Dictionary &track : _rows()) {
					height += _row_height(track);
				}
				scroll = CLAMP(scroll + (up ? -20 : 20) * EDSCALE, real_t(0), MAX(real_t(0), height + ruler - get_size().y));
			} else if (button->is_shift_pressed()) {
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
			accept_event();
			return;
		}
		if (index == MouseButton::RIGHT) {
			if (!button->is_pressed()) {
				return;
			}
			grab_focus();
			accept_event();
			int edge = 0;
			const String clip = position.x >= _gutter() ? _clip_at(position, edge) : String();
			if (clip.is_empty() || !selection.has(clip)) {
				select_clip(clip);
			} else {
				selected_clip = clip;
			}
			selected_track = _track_at(position.y);
			selected_marker = -1;
			queue_redraw();
			menu_callback.call(get_screen_position() + position, _snap(_x_to_time(MAX(position.x, _gutter())), PackedStringArray()), selected_track, clip);
			return;
		}
		if (index != MouseButton::LEFT) {
			return;
		}
		if (!button->is_pressed()) {
			const DragMode finished = drag;
			drag = DRAG_NONE;
			mouse = position;
			const int clip_index = StudioKimyaSequence::find_clip(data, selected_clip);
			if (finished == DRAG_CLIP && drag_moved && clip_index >= 0) {
				double shift = 0.0;
				HashMap<String, String> targets;
				_move_targets(shift, targets);
				const Array clips = _clips();
				for (const KeyValue<String, Dictionary> &E : originals) {
					const int index = StudioKimyaSequence::find_clip(data, E.key);
					if (index >= 0) {
						Dictionary clip = clips[index];
						clip["start_sec"] = double(E.value.get("start_sec", 0.0)) + shift;
						clip["track"] = targets[E.key];
					}
				}
				selected_track = targets[selected_clip];
				for (const KeyValue<String, Dictionary> &E : originals) {
					StudioKimyaSequence::overwrite(data, E.key);
				}
				_changed();
			} else if ((finished == DRAG_IN || finished == DRAG_OUT) && drag_moved && clip_index >= 0) {
				for (const KeyValue<String, Dictionary> &E : originals) {
					StudioKimyaSequence::overwrite(data, E.key);
				}
				_changed();
				resized_callback.call(selected_clip);
			} else if (finished == DRAG_MARQUEE && !drag_moved) {
				seek_callback.call(MAX(0.0, _x_to_time(position.x))); // A plain click on empty space.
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
		press = mouse = position;
		drag_moved = false;
		if (position.x < _gutter()) {
			if (position.y < ruler) {
				beats_callback.call(get_screen_position() + Vector2(0, ruler));
				return;
			}
			const String track = _track_at(position.y);
			if (track.is_empty()) {
				return;
			}
			selected_track = track;
			static const char *keys[] = { "mute", "solo", "lock" };
			for (int flag = 0; flag < 3; flag++) {
				if (_flag_rect(track, flag).has_point(position)) {
					Dictionary entry = _tracks()[StudioKimyaSequence::find_track(data, track)];
					entry[keys[flag]] = !bool(entry.get(keys[flag], false));
					_changed();
					return;
				}
			}
			if (button->is_double_click()) {
				rename_callback.call_deferred(track);
			}
			queue_redraw();
			return;
		}
		selected_marker = position.y < ruler ? _marker_at(position.x) : -1;
		if (selected_marker >= 0) {
			drag = DRAG_MARKER;
			set_selection(PackedStringArray());
			selected_marker = _marker_at(position.x);
			return;
		}
		if (position.y < ruler) {
			drag = DRAG_PLAYHEAD;
			seek_callback.call(MAX(0.0, _x_to_time(position.x)));
			return;
		}
		int edge = 0;
		const String clip = _clip_at(position, edge);
		selected_track = _track_at(position.y);
		if (clip.is_empty()) {
			marquee_base = button->is_shift_pressed() ? selection : PackedStringArray();
			set_selection(marquee_base);
			selected_track = _track_at(position.y);
			drag = DRAG_MARQUEE;
			return;
		}
		PackedStringArray one;
		one.push_back(clip);
		const PackedStringArray group = _with_links(one);
		if (blade) {
			if (!_any_locked(group) && StudioKimyaSequence::split_clips(data, group, _snap(_x_to_time(position.x), PackedStringArray())) > 0) {
				_changed();
			}
			return;
		}
		if (button->is_double_click()) {
			open_callback.call(clip);
			return;
		}
		if (button->is_shift_pressed()) {
			PackedStringArray next = selection;
			const bool drop = next.has(clip);
			for (const String &id : group) {
				if (drop) {
					next.erase(id);
				} else if (!next.has(id)) {
					next.push_back(id);
				}
			}
			set_selection(next);
			return;
		}
		if (!selection.has(clip)) {
			set_selection(group);
		}
		selected_clip = clip;
		selected_track = _track_at(position.y);
		drag = edge < 0 ? DRAG_IN : (edge > 0 ? DRAG_OUT : DRAG_CLIP);
		originals.clear();
		PackedStringArray dragged = drag == DRAG_CLIP ? _with_links(selection) : group;
		if (_any_locked(dragged)) {
			drag = DRAG_NONE;
		} else {
			const Dictionary grabbed = _clips()[StudioKimyaSequence::find_clip(data, clip)];
			const double grabbed_edge = drag == DRAG_IN ? double(grabbed.get("start_sec", 0.0)) : StudioKimyaSequence::clip_end(grabbed);
			for (const String &id : dragged) {
				const Dictionary other = _clips()[StudioKimyaSequence::find_clip(data, id)];
				// A partner trimmed apart (a J or L cut) keeps its own edge.
				const double other_edge = drag == DRAG_IN ? double(other.get("start_sec", 0.0)) : StudioKimyaSequence::clip_end(other);
				if (drag == DRAG_CLIP || Math::abs(other_edge - grabbed_edge) < 0.001) {
					originals[id] = other.duplicate(true);
				}
			}
		}
		queue_redraw();
		return;
	}
	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_null()) {
		return;
	}
	mouse = motion->get_position();
	if (drag == DRAG_NONE) {
		int edge = 0;
		const bool over = mouse.x >= _gutter() && !_clip_at(mouse, edge).is_empty() && edge != 0;
		set_default_cursor_shape(blade ? CURSOR_CROSS : (over ? CURSOR_HSIZE : CURSOR_ARROW));
		return;
	}
	drag_moved = drag_moved || mouse.distance_to(press) > 3 * EDSCALE;
	if (drag == DRAG_PLAYHEAD) {
		seek_callback.call(MAX(0.0, _x_to_time(mouse.x)));
	} else if (drag == DRAG_PAN) {
		view_start = MAX(0.0, view_start - motion->get_relative().x / (pixels_per_second * EDSCALE));
		queue_redraw();
	} else if (drag == DRAG_MARQUEE && drag_moved) {
		const Rect2 box = _marquee_rect();
		PackedStringArray hit = marquee_base;
		const Array clips = _clips();
		for (int i = 0; i < clips.size(); i++) {
			const Dictionary clip = clips[i];
			const String track = clip.get("track", String());
			if (StudioKimyaSequence::is_locked(data, track)) {
				continue;
			}
			const real_t left = _time_to_x(clip.get("start_sec", 0.0));
			const int index = StudioKimyaSequence::find_track(data, track);
			const Rect2 area(left, _row_top(track), _time_to_x(StudioKimyaSequence::clip_end(clip)) - left, _row_height(_tracks()[index]));
			if (box.intersects(area) && !hit.has(clip.get("id", String()))) {
				hit.push_back(clip.get("id", String()));
			}
		}
		set_selection(_with_links(hit));
	} else if (drag == DRAG_CLIP) {
		queue_redraw();
	} else if (drag_moved && (drag == DRAG_IN || drag == DRAG_OUT)) {
		_trim();
		_changed();
	} else if (drag_moved && drag == DRAG_MARKER) {
		Array markers = _markers();
		if (selected_marker >= 0 && selected_marker < markers.size()) {
			markers[selected_marker] = MAX(0.0, _x_to_time(mouse.x));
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
	set_custom_minimum_size(Size2(GUTTER + 120, RULER + VIDEO_ROW + AUDIO_ROW * 2) * EDSCALE);
	set_tooltip_text(TTR("Drag clips to move them, their edges to trim; a drop over another clip overwrites it. Drag empty space for a box, Shift+click adds. B is the blade, A the selection tool, S snapping. Double-click opens a shot. Wheel zooms, Shift+wheel or middle-drag pans."));
}

// ---------------------------------------------------------------------------------------------
// StudioKimyaTimelinePage.

enum {
	MENU_ADD_SHOT = 1,
	MENU_NEW_SHOT,
	MENU_ADD_MEDIA,
	MENU_SPLIT,
	MENU_CUT,
	MENU_COPY,
	MENU_PASTE,
	MENU_DUPLICATE,
	MENU_DELETE,
	MENU_EXTRACT_AUDIO,
	MENU_VIDEO_TRACK,
	MENU_AUDIO_TRACK,
	MENU_RENAME_TRACK,
	MENU_DELETE_TRACK,
	MENU_LINK,
	MENU_UNLINK,
	MENU_SEND,
};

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
	pending_durations = Dictionary();
	history_pending = false;
}

void StudioKimyaTimelinePage::_commit_history() {
	history_pending = false;
	if (data == committed && pending_durations.is_empty()) {
		return;
	}
	Dictionary step;
	step["data"] = committed;
	step["durations"] = pending_durations;
	undo_stack.push_back(step);
	if (undo_stack.size() > HISTORY_LIMIT) {
		undo_stack.remove_at(0);
	}
	redo_stack.clear();
	committed = data.duplicate(true);
	pending_durations = Dictionary();
}

// Undo and redo: take a step from one stack and leave the way back on the other.
void StudioKimyaTimelinePage::_step_history(Vector<Dictionary> &r_from, Vector<Dictionary> &r_to) {
	const Dictionary step = r_from[r_from.size() - 1];
	r_from.remove_at(r_from.size() - 1);
	const Dictionary durations = step["durations"];
	const Array paths = durations.keys();
	Dictionary now;
	for (int i = 0; i < paths.size(); i++) {
		now[paths[i]] = get_duration_callback.call(paths[i]);
		set_duration_callback.call(paths[i], durations[paths[i]]);
	}
	Dictionary back;
	back["data"] = data.duplicate(true);
	back["durations"] = now;
	r_to.push_back(back);
	data = Dictionary(step["data"]).duplicate(true);
	committed = data.duplicate(true);
	compositor->forget();
	tracks->set_data(data, fps);
	_refresh_fields();
	_load_media();
	_set_dirty();
	history_pending = false; // _set_dirty() marks one; this state is already on a stack.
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
	_step_history(undo_stack, redo_stack);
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
	_step_history(redo_stack, undo_stack);
	status_label->set_text(TTR("Redone."));
}

// The selected clip when the playhead is over it, else the picture's clip.
void StudioKimyaTimelinePage::_split_pressed() {
	const double at = playing ? clock : time;
	const Array clips = data["clips"];
	const auto under = [&](const String &p_id) {
		const int index = StudioKimyaSequence::find_clip(data, p_id);
		return index >= 0 && at > double(Dictionary(clips[index]).get("start_sec", 0.0)) && at < StudioKimyaSequence::clip_end(clips[index]);
	};
	PackedStringArray ids;
	for (const String &id : tracks->get_selection()) {
		if (under(id)) {
			ids.push_back(id);
		}
	}
	if (ids.is_empty()) { // Nothing selected there: the picture's clip.
		double source = 0.0;
		const int index = StudioKimyaSequence::video_clip_at(data, at, source);
		if (index >= 0) {
			const String id = Dictionary(clips[index]).get("id", String());
			PackedStringArray group;
			if (tracks->is_linked()) {
				group = StudioKimyaSequence::linked_clips(data, id);
			} else {
				group.push_back(id);
			}
			ids = group;
		}
	}
	for (const String &id : ids) {
		const int index = StudioKimyaSequence::find_clip(data, id);
		if (StudioKimyaSequence::is_locked(data, Dictionary(clips[index]).get("track", String()))) {
			status_label->set_text(TTR("A track there is locked."));
			return;
		}
	}
	if (StudioKimyaSequence::split_clips(data, ids, at) == 0) {
		status_label->set_text(TTR("Put the playhead inside a clip to split it."));
		return;
	}
	tracks->set_data(data, fps);
	_tracks_changed();
	status_label->set_text(TTR("Split."));
}

void StudioKimyaTimelinePage::_clip_resized(const String &p_clip_id) {
	const int index = StudioKimyaSequence::find_clip(data, p_clip_id);
	if (index < 0) {
		return;
	}
	const Dictionary clip = Array(data["clips"])[index];
	if (String(clip.get("kind", "shot")) != "shot") {
		return;
	}
	const String path = clip.get("path", String());
	const double wanted = StudioKimyaSequence::shot_out(data, path); // The longest of this shot's clips.
	const double current = get_duration_callback.call(path);
	if (wanted <= 0.0 || current <= 0.0 || Math::is_equal_approx(wanted, current)) {
		return;
	}
	if (!pending_durations.has(path)) {
		pending_durations[path] = current;
	}
	set_duration_callback.call(path, wanted);
	compositor->forget();
	_seek(time);
	status_label->set_text(vformat(TTR("%s is now %s s long."), path.get_file().get_basename(), String::num(wanted, 2)));
}

void StudioKimyaTimelinePage::_refresh_view() {
	if (!loaded || !dirty) {
		_load(); // A project may have been initialized since, or the file changed outside.
	}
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
	compositor->forget(); // Saved edits on the Nodes page show.
	compositor->set_live(true);
	mixer->forget();
	tracks->clear_peaks();
	_refresh_fields();
	_load_media();
	refresh_output();
}

void StudioKimyaTimelinePage::refresh_output() {
	if (!loaded) {
		return;
	}
	String error;
	const Dictionary output = StudioKimyaProject::read_output(error);
	fps = MAX(1.0, double(output.get("fps", 12)));
	const Size2i size(MAX(int(output.get("width", 1920)), 1), MAX(int(output.get("height", 1080)), 1));
	viewer_frame->set_ratio(double(size.x) / size.y);
	compositor->set_output(size, 1280); // The preview is drawn no larger than this.
	tracks->set_data(data, fps);
	_seek(MIN(time, _length()));
}

Dictionary StudioKimyaTimelinePage::get_data() {
	if (!loaded) {
		_load();
	}
	return data;
}

bool StudioKimyaTimelinePage::get_autosave(Dictionary &r_data) const {
	if (!dirty) {
		return false;
	}
	r_data = data;
	return true;
}

void StudioKimyaTimelinePage::reload_from_disk() {
	dirty = false;
	loaded = false;
	if (is_visible_in_tree()) {
		_refresh_view();
	}
	if (dirty_callback.is_valid()) {
		dirty_callback.call();
	}
}

void StudioKimyaTimelinePage::reset_layout() {
	dock->reset();
}

void StudioKimyaTimelinePage::set_shot_callbacks(const Callable &p_create, const Callable &p_get_duration, const Callable &p_set_duration) {
	create_shot_callback = p_create;
	get_duration_callback = p_get_duration;
	set_duration_callback = p_set_duration;
}

void StudioKimyaTimelinePage::_refresh_fields() {
	bpm_spin->set_value_no_signal(data.get("bpm", 120.0));
	snap_check->set_pressed_no_signal(data.get("snap_to_beats", true));
	snap_button->set_pressed_no_signal(data.get("snapping", true));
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
	_load_media();
	_seek(MIN(time, _length()));
}

void StudioKimyaTimelinePage::_load_media() {
	const Array clips = data.get("clips", Array());
	for (int i = 0; i < clips.size(); i++) {
		Dictionary clip = clips[i];
		if (String(clip.get("kind", String())) != "audio") {
			continue;
		}
		const String path = clip.get("path", String());
		if (double(clip.get("source_sec", 0.0)) <= 0.0) {
			const double length = StudioKimyaSequence::media_length(path);
			if (length > 0.0) {
				clip["source_sec"] = length; // For the waveform and trimming.
			}
		}
		if (!tracks->has_peaks(path)) {
			tracks->set_peaks(path, path.get_extension().to_lower() == "wav" ? _wav_peaks(path) : Vector<float>());
		}
	}
}

double StudioKimyaTimelinePage::_length() const {
	return StudioKimyaSequence::total_length(data);
}

void StudioKimyaTimelinePage::_seek(double p_time) {
	time = CLAMP(Math::floor(p_time * fps + 1e-6) / fps, 0.0, _length());
	clock = time;
	if (playing) {
		mixer->stop(); // It starts again at the new place.
	}
	_show_time();
}

void StudioKimyaTimelinePage::_scrub(double p_time) {
	const double before = time;
	_seek(p_time);
	if (playing || Math::is_equal_approx(before, time)) {
		return;
	}
	mixer->stop();
	mixer->sync(data, time);
	scrub_left = 0.1;
}

void StudioKimyaTimelinePage::_show_time() {
	tracks->set_time(time);
	const int frame = int(Math::floor(time * fps + 1e-6));
	time_label->set_text(vformat(TTR("Frame %d  |  %.2f s / %.2f s  |  %d fps"), frame, time, _length(), int(fps)));
	_apply_preview();
	_refresh_inspector();
}

void StudioKimyaTimelinePage::_apply_preview() {
	String problem;
	if (!compositor->show_timeline(data, time, fps, problem)) {
		status_label->set_text(problem);
	}
	const Vector<StudioKimyaSequence::Layer> layers = StudioKimyaSequence::layers_at(data, time);
	if (layers.is_empty()) {
		clip_label->set_text(_length() > 0.0 ? TTR("Gap (black).") : TTR("No clips."));
		return;
	}
	const StudioKimyaSequence::Layer &top = layers[layers.size() - 1];
	const Dictionary clip = Array(data["clips"])[top.clip];
	const int track = StudioKimyaSequence::find_track(data, clip.get("track", String()));
	const String name = track >= 0 ? String(Dictionary(Array(data["tracks"])[track]).get("name", String())) : String();
	clip_label->set_text(vformat(TTR("%s: %s at %s s"), name, String(clip.get("path", String())).get_file().get_basename(), String::num(top.source_time, 2)));
}

void StudioKimyaTimelinePage::_refresh_inspector() {
	inspected = tracks->get_selected_clip();
	const int index = StudioKimyaSequence::find_clip(data, inspected);
	if (index < 0) {
		inspector->show_clip(Dictionary(), 0.0, fps);
		return;
	}
	const Dictionary clip = Array(data["clips"])[index];
	const double local = CLAMP(time - double(clip.get("start_sec", 0.0)), 0.0, StudioKimyaSequence::clip_length(clip));
	inspector->show_clip(clip, double(clip.get("in_sec", 0.0)) + local, fps);
}

void StudioKimyaTimelinePage::_inspector_changed() {
	_set_dirty();
	_apply_preview();
}

void StudioKimyaTimelinePage::_set_blade(bool p_blade) {
	select_button->set_pressed_no_signal(!p_blade);
	blade_button->set_pressed_no_signal(p_blade);
	tracks->set_blade(p_blade);
}

void StudioKimyaTimelinePage::_snapping_toggled(bool p_on) {
	data["snapping"] = p_on;
	snap_button->set_pressed_no_signal(p_on);
	tracks->set_data(data, fps);
	_set_dirty();
}

void StudioKimyaTimelinePage::_link_toggled(bool p_on) {
	tracks->set_linked(p_on);
	status_label->set_text(p_on ? TTR("Linked clips are edited together.") : TTR("Linked clips are edited one by one."));
}

void StudioKimyaTimelinePage::_show_beats(const Vector2 &p_position) {
	beats_popup->set_position(p_position);
	beats_popup->reset_size();
	beats_popup->popup();
}

void StudioKimyaTimelinePage::_play_pressed() {
	if (playing) {
		playing = false;
		mixer->stop();
	} else {
		if (_length() <= 0.0) {
			return;
		}
		if (time >= _length() - 1.0 / fps) {
			_seek(0.0);
		}
		playing = true;
		scrub_left = 0.0;
		mixer->stop(); // A scrub snippet, if one is sounding.
		mixer->sync(data, clock);
	}
	play_button->set_text(playing ? TTR("Pause") : TTR("Play"));
}

void StudioKimyaTimelinePage::_stop_pressed() {
	playing = false;
	mixer->stop();
	play_button->set_text(TTR("Play"));
	_seek(0.0);
}

// ---------------------------------------------------------------------------------------------
// Clips and tracks.

// p_preferred, else the selected track, else the first one, of that type.
String StudioKimyaTimelinePage::_target_track(const String &p_type, const String &p_preferred) const {
	const Array all = data.get("tracks", Array());
	for (const String &id : { p_preferred, tracks->get_selected_track() }) {
		const int index = StudioKimyaSequence::find_track(data, id);
		if (index >= 0 && String(Dictionary(all[index]).get("type", String())) == p_type) {
			return id;
		}
	}
	return StudioKimyaSequence::first_track(data, p_type);
}

double StudioKimyaTimelinePage::_track_end(const String &p_track) const {
	const Array clips = data.get("clips", Array());
	double end = 0.0;
	for (int i = 0; i < clips.size(); i++) {
		if (String(Dictionary(clips[i]).get("track", String())) == p_track) {
			end = MAX(end, StudioKimyaSequence::clip_end(clips[i]));
		}
	}
	return end;
}

void StudioKimyaTimelinePage::_place(const Dictionary &p_clip) {
	if (StudioKimyaSequence::is_locked(data, p_clip.get("track", String()))) {
		status_label->set_text(TTR("That track is locked."));
		return;
	}
	const String id = p_clip["id"];
	StudioKimyaSequence::fill_clip_defaults(p_clip);
	Array clips = data["clips"];
	clips.push_back(p_clip);
	StudioKimyaSequence::overwrite(data, id);
	tracks->set_data(data, fps);
	tracks->select_clip(id);
	_tracks_changed();
}

static Dictionary _new_clip(const Dictionary &p_data, const String &p_track, const String &p_kind, const String &p_path, double p_start, double p_in, double p_out) {
	Dictionary clip;
	clip["id"] = StudioKimyaSequence::make_clip_id(p_data);
	clip["track"] = p_track;
	clip["kind"] = p_kind;
	clip["path"] = p_path;
	clip["start_sec"] = MAX(0.0, p_start);
	clip["in_sec"] = p_in;
	clip["out_sec"] = MAX(p_out, p_in + StudioKimyaSequence::MIN_CLIP);
	return clip;
}

static String _free_audio_track(Dictionary &r_data, double p_start, double p_end);

void StudioKimyaTimelinePage::_add_shot(const String &p_path, const String &p_track, double p_start) {
	String error;
	const Dictionary shot = StudioKimyaGraph::read_shot(p_path, error);
	if (shot.is_empty()) {
		status_label->set_text(error);
		return;
	}
	const double duration = get_duration_callback.call(p_path); // The Nodes page may hold an unsaved one.
	_place(_new_clip(data, _target_track("video", p_track), "shot", p_path, p_start, 0.0, duration > 0.0 ? duration : double(shot.get("duration", 5.0))));
}

double StudioKimyaTimelinePage::_add_media(const String &p_path, const String &p_track, double p_start) {
	const String kind = StudioKimyaSequence::kind_of_file(p_path);
	if (kind.is_empty()) {
		return -1.0;
	}
	double length = kind == "image" ? StudioKimyaSequence::IMAGE_SECONDS : StudioKimyaSequence::media_length(p_path);
	if (length <= 0.0 && kind == "audio") {
		status_label->set_text(vformat(TTR("Can't load %s as audio."), p_path));
		return -1.0;
	}
	const String track = _target_track(StudioKimyaSequence::track_type_for(kind), p_track);
	if (StudioKimyaSequence::is_locked(data, track)) {
		status_label->set_text(TTR("That track is locked."));
		return -1.0;
	}
	const bool measured = length > 0.0;
	if (!measured) {
		length = 10.0; // A video FFmpeg couldn't measure; trim it on the track.
	}
	Dictionary clip = _new_clip(data, track, kind, p_path, p_start, 0.0, length);
	if (measured && kind != "image") {
		clip["source_sec"] = length;
	}
	// A video with sound brings it along, linked.
	String wav;
	String problem;
	if (kind == "video") {
		wav = StudioKimyaVideo::extract_audio(p_path, problem);
	}
	const double sound_length = wav.is_empty() ? 0.0 : StudioKimyaSequence::media_length(wav);
	if (sound_length > 0.0) {
		clip["link_id"] = StudioKimyaSequence::make_link_id(data);
	}
	_place(clip);
	if (sound_length > 0.0) {
		const double out = MIN(length, sound_length);
		Dictionary sound = _new_clip(data, _free_audio_track(data, p_start, p_start + out), "audio", wav, p_start, 0.0, out);
		sound["source_sec"] = sound_length;
		sound["link_id"] = clip["link_id"];
		_place(sound);
		tracks->select_clip(clip["id"]);
	} else if (!problem.is_empty()) {
		status_label->set_text(vformat(TTR("Added without sound. %s"), problem));
	}
	return p_start + length;
}

void StudioKimyaTimelinePage::_add_clip_pressed() {
	if (shot_option->get_selected() < 0) {
		status_label->set_text(TTR("No shots to add. Press + New Shot Clip."));
		return;
	}
	const String track = _target_track("video", String());
	_add_shot(shot_option->get_item_metadata(shot_option->get_selected()), track, _track_end(track));
}

void StudioKimyaTimelinePage::_new_shot_clip(const String &p_track, double p_start) {
	const String path = create_shot_callback.call();
	if (path.is_empty()) {
		return;
	}
	const int item = shot_option->get_item_count();
	shot_option->add_item(path.get_file().get_basename());
	shot_option->set_item_metadata(item, path);
	shot_option->select(item);
	_add_shot(path, p_track, p_start);
	status_label->set_text(vformat(TTR("Made %s. Double-click its clip to build it in Nodes."), path));
}

void StudioKimyaTimelinePage::_new_shot_pressed() {
	const String track = _target_track("video", String());
	_new_shot_clip(track, _track_end(track));
}

void StudioKimyaTimelinePage::_delete_pressed() {
	tracks->delete_selection();
}

Array StudioKimyaTimelinePage::_selected_clips() const {
	const Array clips = data["clips"];
	Array chosen;
	for (const String &id : tracks->get_selection()) {
		const int index = StudioKimyaSequence::find_clip(data, id);
		if (index >= 0) {
			chosen.push_back(Dictionary(clips[index]).duplicate(true));
		}
	}
	return chosen;
}

void StudioKimyaTimelinePage::_insert_clips(const Array &p_clips, double p_at, const String &p_track) {
	if (p_clips.is_empty()) {
		return;
	}
	double first = 1e18;
	for (int i = 0; i < p_clips.size(); i++) {
		first = MIN(first, double(Dictionary(p_clips[i]).get("start_sec", 0.0)));
	}
	Array placed;
	for (int i = 0; i < p_clips.size(); i++) {
		Dictionary clip = Dictionary(p_clips[i]).duplicate(true);
		const String type = StudioKimyaSequence::track_type_for(clip.get("kind", "shot"));
		String track = clip.get("track", String());
		if (p_clips.size() == 1) {
			track = _target_track(type, p_track);
		} else if (StudioKimyaSequence::find_track(data, track) < 0) {
			track = StudioKimyaSequence::first_track(data, type);
		}
		if (StudioKimyaSequence::is_locked(data, track)) {
			status_label->set_text(TTR("A track there is locked."));
			return;
		}
		clip["track"] = track;
		clip["start_sec"] = MAX(0.0, p_at + double(clip.get("start_sec", 0.0)) - first);
		placed.push_back(clip);
	}
	Array clips = data["clips"];
	HashMap<String, String> links; // Old link -> the copies' own.
	PackedStringArray ids;
	for (int i = 0; i < placed.size(); i++) {
		Dictionary clip = placed[i];
		clip["id"] = StudioKimyaSequence::make_clip_id(data);
		const String link = clip.get("link_id", String());
		if (!link.is_empty()) {
			if (!links.has(link)) {
				links[link] = StudioKimyaSequence::make_link_id(data);
			}
			clip["link_id"] = links[link];
		}
		clips.push_back(clip);
		ids.push_back(clip["id"]);
	}
	for (const String &id : ids) {
		StudioKimyaSequence::overwrite(data, id);
		clips = data["clips"];
	}
	tracks->set_data(data, fps);
	tracks->set_selection(ids);
	_tracks_changed();
}

void StudioKimyaTimelinePage::_link_selected(bool p_link) {
	const Array clips = data["clips"];
	PackedStringArray ids = tracks->get_selection();
	if (p_link) {
		if (ids.size() < 2) {
			status_label->set_text(TTR("Select two or more clips to link."));
			return;
		}
	} else {
		for (const String &id : tracks->get_selection()) {
			for (const String &other : StudioKimyaSequence::linked_clips(data, id)) {
				if (!ids.has(other)) {
					ids.push_back(other);
				}
			}
		}
	}
	const String link = p_link ? StudioKimyaSequence::make_link_id(data) : String();
	for (const String &id : ids) {
		const int index = StudioKimyaSequence::find_clip(data, id);
		if (index < 0) {
			continue;
		}
		Dictionary clip = clips[index];
		if (p_link) {
			clip["link_id"] = link;
		} else {
			clip.erase("link_id");
		}
	}
	tracks->set_data(data, fps);
	_tracks_changed();
}

void StudioKimyaTimelinePage::_copy() {
	const Array chosen = _selected_clips();
	if (!chosen.is_empty()) {
		clipboard = chosen;
	}
}

void StudioKimyaTimelinePage::_cut() {
	if (!tracks->get_selection().is_empty()) {
		_copy();
		tracks->delete_selection();
	}
}

void StudioKimyaTimelinePage::_paste(const String &p_track, double p_start) {
	_insert_clips(clipboard, p_start, p_track);
}

void StudioKimyaTimelinePage::_duplicate() {
	const Array chosen = _selected_clips();
	double end = 0.0;
	for (int i = 0; i < chosen.size(); i++) {
		end = MAX(end, StudioKimyaSequence::clip_end(chosen[i]));
	}
	_insert_clips(chosen, end, chosen.size() == 1 ? String(Dictionary(chosen[0]).get("track", String())) : String());
}

// Audio from a video goes on the first audio track with room, else a new one, so no music is overwritten.
static String _free_audio_track(Dictionary &r_data, double p_start, double p_end) {
	const Array all = r_data.get("tracks", Array());
	for (int i = 0; i < all.size(); i++) {
		const Dictionary track = all[i];
		const String id = track.get("id", String());
		if (String(track.get("type", String())) == "audio" && !StudioKimyaSequence::is_locked(r_data, id) && StudioKimyaSequence::is_free(r_data, id, p_start, p_end)) {
			return id;
		}
	}
	return StudioKimyaSequence::add_track(r_data, "audio");
}

void StudioKimyaTimelinePage::_extract_audio(const String &p_clip_id) {
	const int index = StudioKimyaSequence::find_clip(data, p_clip_id);
	if (index < 0) {
		return;
	}
	const Dictionary source = Array(data["clips"])[index];
	String error;
	const String wav = StudioKimyaVideo::extract_audio(source.get("path", String()), error);
	if (wav.is_empty()) {
		status_label->set_text(error);
		return;
	}
	const double start = source.get("start_sec", 0.0);
	const double in = source.get("in_sec", 0.0);
	const double length = StudioKimyaSequence::media_length(wav);
	const double out = length > 0.0 ? MIN(double(source.get("out_sec", 0.0)), length) : double(source.get("out_sec", 0.0));
	if (out - in < StudioKimyaSequence::MIN_CLIP) {
		status_label->set_text(TTR("The video's audio ends before this clip starts."));
		return;
	}
	Dictionary clip = _new_clip(data, _free_audio_track(data, start, start + out - in), "audio", wav, start, in, out);
	clip["source_sec"] = length;
	_place(clip);
}

void StudioKimyaTimelinePage::add_video_audio(const String &p_video, const String &p_shot_path, double p_start_time, double p_in_offset) {
	if (!loaded) {
		_load();
	}
	// Where the shot's clip puts the video, if the shot is on the timeline.
	double at = p_start_time;
	double end = -1.0;
	const Array clips = data.get("clips", Array());
	for (int i = 0; i < clips.size(); i++) {
		const Dictionary clip = clips[i];
		if (String(clip.get("kind", String())) == "shot" && String(clip.get("path", String())) == p_shot_path) {
			at = double(clip.get("start_sec", 0.0)) + p_start_time - double(clip.get("in_sec", 0.0));
			end = StudioKimyaSequence::clip_end(clip);
			break;
		}
	}
	String error;
	const String wav = StudioKimyaVideo::extract_audio(p_video, error);
	if (wav.is_empty()) {
		EditorNode::get_singleton()->show_warning(error);
		return;
	}
	const double in = p_in_offset + MAX(0.0, -at);
	at = MAX(0.0, at);
	const double length = StudioKimyaSequence::media_length(wav);
	double out = length;
	if (end >= 0.0) {
		out = MIN(out, in + end - at);
	}
	if (out - in < StudioKimyaSequence::MIN_CLIP) {
		EditorNode::get_singleton()->show_warning(TTR("The video's audio ends before the shot would play it."));
		return;
	}
	Dictionary clip = _new_clip(data, _free_audio_track(data, at, at + out - in), "audio", wav, at, in, out);
	clip["source_sec"] = length;
	_place(clip);
}

bool StudioKimyaTimelinePage::drop_files(const PackedStringArray &p_files, const Point2 &p_global) {
	if (!is_visible_in_tree() || !get_global_rect().has_point(p_global)) {
		return false;
	}
	double at = -1.0;
	String track;
	tracks->locate(p_global, at, track);
	if (at < 0.0) {
		at = time;
	}
	PackedStringArray skipped;
	int added = 0;
	for (const String &file : p_files) {
		const String kind = StudioKimyaSequence::kind_of_file(file);
		if (kind.is_empty()) {
			skipped.push_back(file.get_file());
			continue;
		}
		String error;
		const String path = StudioKimyaProject::import_media(file, error, kind == "image" ? String() : String("media"));
		if (path.is_empty()) {
			status_label->set_text(error);
			continue;
		}
		const double end = _add_media(path, track, at);
		if (end >= 0.0) {
			added++;
			at = end; // The next file follows.
		}
	}
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->scan_changes();
	}
	if (!skipped.is_empty()) {
		status_label->set_text(vformat(TTR("Added %d. The Timeline takes video, image and audio files only: %s"), added, String(", ").join(skipped)));
	}
	return true;
}

void StudioKimyaTimelinePage::_add_track_pressed(const String &p_type) {
	StudioKimyaSequence::add_track(data, p_type);
	tracks->set_data(data, fps);
	_tracks_changed();
}

void StudioKimyaTimelinePage::_add_audio_pressed() {
	menu_time = time;
	menu_track = String();
	audio_dialog->popup_file_dialog();
}

void StudioKimyaTimelinePage::_audio_chosen(const String &p_path) {
	String error;
	const String path = StudioKimyaProject::import_media(p_path, error, StudioKimyaSequence::kind_of_file(p_path) == "image" ? String() : String("media"));
	if (path.is_empty()) {
		status_label->set_text(error);
		return;
	}
	_add_media(path, menu_track, menu_time);
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->scan_changes();
	}
}

void StudioKimyaTimelinePage::_show_menu(const Vector2 &p_position, double p_time, const String &p_track, const String &p_clip) {
	menu_time = p_time;
	menu_track = p_track;
	menu_clip = p_clip;
	const int clip_index = StudioKimyaSequence::find_clip(data, p_clip);
	const String kind = clip_index >= 0 ? String(Dictionary(Array(data["clips"])[clip_index]).get("kind", String())) : String();
	menu->clear();
	menu->add_item(TTR("Add Shot"), MENU_ADD_SHOT);
	menu->add_item(TTR("New Shot Clip"), MENU_NEW_SHOT);
	menu->add_item(TTR("Add Media..."), MENU_ADD_MEDIA);
	menu->add_separator();
	menu->add_item(TTR("Split at Playhead (Ctrl+B)"), MENU_SPLIT);
	menu->add_item(TTR("Cut (Ctrl+X)"), MENU_CUT);
	menu->add_item(TTR("Copy (Ctrl+C)"), MENU_COPY);
	menu->add_item(TTR("Paste (Ctrl+V)"), MENU_PASTE);
	menu->add_item(TTR("Duplicate (Ctrl+D)"), MENU_DUPLICATE);
	menu->add_item(TTR("Delete (Del)"), MENU_DELETE);
	if (kind == "video") {
		menu->add_item(TTR("Extract Audio to Timeline"), MENU_EXTRACT_AUDIO);
	}
	if (kind == "video" || kind == "image") {
		menu->add_item(TTR("Send to Nodes Shot..."), MENU_SEND);
	}
	if (clip_index >= 0) {
		menu->add_item(TTR("Link"), MENU_LINK);
		menu->add_item(TTR("Unlink"), MENU_UNLINK);
		menu->set_item_disabled(menu->get_item_index(MENU_LINK), tracks->get_selection().size() < 2);
	}
	menu->add_separator();
	menu->add_item(TTR("Add Video Track"), MENU_VIDEO_TRACK);
	menu->add_item(TTR("Add Audio Track"), MENU_AUDIO_TRACK);
	const int track_index = StudioKimyaSequence::find_track(data, p_track);
	if (track_index >= 0) {
		menu->add_item(TTR("Rename Track..."), MENU_RENAME_TRACK);
		menu->add_item(TTR("Delete Empty Track"), MENU_DELETE_TRACK);
		const Array all = data["tracks"];
		const String type = Dictionary(all[track_index]).get("type", String());
		int of_type = 0;
		for (int i = 0; i < all.size(); i++) {
			of_type += String(Dictionary(all[i]).get("type", String())) == type ? 1 : 0;
		}
		menu->set_item_disabled(menu->get_item_index(MENU_DELETE_TRACK), of_type < 2 || _track_end(p_track) > 0.0);
	}
	menu->set_item_disabled(menu->get_item_index(MENU_ADD_SHOT), shot_option->get_selected() < 0);
	menu->set_item_disabled(menu->get_item_index(MENU_PASTE), clipboard.is_empty());
	for (const int id : { MENU_CUT, MENU_COPY, MENU_DUPLICATE, MENU_DELETE }) {
		menu->set_item_disabled(menu->get_item_index(id), clip_index < 0);
	}
	menu->set_position(p_position);
	menu->reset_size();
	menu->popup();
}

void StudioKimyaTimelinePage::_menu_pressed(int p_id) {
	switch (p_id) {
		case MENU_ADD_SHOT: {
			_add_shot(shot_option->get_item_metadata(shot_option->get_selected()), menu_track, menu_time);
		} break;
		case MENU_NEW_SHOT: {
			_new_shot_clip(menu_track, menu_time);
		} break;
		case MENU_LINK: {
			_link_selected(true);
		} break;
		case MENU_UNLINK: {
			_link_selected(false);
		} break;
		case MENU_SEND: {
			const int index = StudioKimyaSequence::find_clip(data, menu_clip);
			if (index >= 0 && send_callback.is_valid()) {
				send_callback.call_deferred(Dictionary(Array(data["clips"])[index]).get("path", String()));
			}
		} break;
		case MENU_ADD_MEDIA: {
			audio_dialog->popup_file_dialog();
		} break;
		case MENU_SPLIT: {
			_split_pressed();
		} break;
		case MENU_CUT: {
			_cut();
		} break;
		case MENU_COPY: {
			_copy();
		} break;
		case MENU_PASTE: {
			_paste(menu_track, menu_time);
		} break;
		case MENU_DUPLICATE: {
			_duplicate();
		} break;
		case MENU_DELETE: {
			_delete_pressed();
		} break;
		case MENU_EXTRACT_AUDIO: {
			_extract_audio(menu_clip);
		} break;
		case MENU_VIDEO_TRACK: {
			_add_track_pressed("video");
		} break;
		case MENU_AUDIO_TRACK: {
			_add_track_pressed("audio");
		} break;
		case MENU_RENAME_TRACK: {
			_ask_rename(menu_track);
		} break;
		case MENU_DELETE_TRACK: {
			const int index = StudioKimyaSequence::find_track(data, menu_track);
			if (index >= 0) {
				Array all = data["tracks"];
				all.remove_at(index);
				tracks->set_data(data, fps);
				_tracks_changed();
			}
		} break;
	}
}

void StudioKimyaTimelinePage::_ask_rename(const String &p_track) {
	const int index = StudioKimyaSequence::find_track(data, p_track);
	if (index < 0) {
		return;
	}
	rename_track = p_track;
	rename_edit->set_text(Dictionary(Array(data["tracks"])[index]).get("name", String()));
	rename_dialog->popup_centered(Size2i(280, 0) * EDSCALE);
	rename_edit->grab_focus();
	rename_edit->select_all();
}

void StudioKimyaTimelinePage::_renamed() {
	const int index = StudioKimyaSequence::find_track(data, rename_track);
	const String name = rename_edit->get_text().strip_edges();
	if (index >= 0 && !name.is_empty()) {
		Dictionary track = Array(data["tracks"])[index];
		track["name"] = name;
		tracks->set_data(data, fps);
		_tracks_changed();
	}
}

// ---------------------------------------------------------------------------------------------
// Markers.

void StudioKimyaTimelinePage::_marker_pressed() {
	Array markers = data["beat_markers"];
	markers.push_back(playing ? clock : time);
	data["beat_markers"] = StudioKimyaSequence::normalize(data)["beat_markers"];
	tracks->set_data(data, fps);
	_set_dirty();
}

void StudioKimyaTimelinePage::_grid_pressed() {
	// From where the first audio track's first file begins.
	const Array clips = data.get("clips", Array());
	const String music = StudioKimyaSequence::first_track(data, "audio");
	double first = 0.0;
	double earliest = -1.0;
	for (int i = 0; i < clips.size(); i++) {
		const Dictionary clip = clips[i];
		const double start = clip.get("start_sec", 0.0);
		if (String(clip.get("track", String())) == music && (earliest < 0.0 || start < earliest)) {
			earliest = start;
			first = start - double(clip.get("in_sec", 0.0));
		}
	}
	const double end = _length();
	if (end <= 0.0) {
		status_label->set_text(TTR("Add music or clips first, so the beat grid has a length."));
		return;
	}
	data["beat_markers"] = StudioKimyaSequence::make_beat_grid(data.get("bpm", 120.0), first, end);
	tracks->set_data(data, fps);
	_set_dirty();
}

void StudioKimyaTimelinePage::_clear_markers_pressed() {
	data["beat_markers"] = Array();
	tracks->set_data(data, fps);
	_set_dirty();
}

// Left / Right: exactly one frame at the playback rate, inside the timeline.
void StudioKimyaTimelinePage::_step_frame(int p_direction) {
	const double current = playing ? clock : time;
	const double frame = Math::round(current * fps) + p_direction;
	_scrub(CLAMP(frame / fps, 0.0, _length()));
}

void StudioKimyaTimelinePage::_bpm_changed(double p_value) {
	data["bpm"] = p_value;
	_set_dirty();
}

void StudioKimyaTimelinePage::_snap_toggled(bool p_pressed) {
	data["snap_to_beats"] = p_pressed;
	tracks->set_data(data, fps);
	_set_dirty();
}

void StudioKimyaTimelinePage::_open_clip(const String &p_clip_id) {
	const int index = StudioKimyaSequence::find_clip(data, p_clip_id);
	if (index < 0) {
		return;
	}
	const Dictionary clip = Array(data["clips"])[index];
	if (String(clip.get("kind", "shot")) != "shot") {
		return;
	}
	const String path = clip.get("path", String());
	if (!FileAccess::exists(path)) {
		status_label->set_text(vformat(TTR("%s doesn't exist."), path));
		return;
	}
	if (open_shot_callback.is_valid()) {
		// The shot's time under the playhead, else where the clip starts.
		const double local = time - double(clip.get("start_sec", 0.0));
		const double in = clip.get("in_sec", 0.0);
		// Deferred: switching pages in the middle of this control's input would cut it short.
		open_shot_callback.call_deferred(path, p_clip_id, local >= 0.0 && local < StudioKimyaSequence::clip_length(clip) ? in + local : in);
	}
}

// ---------------------------------------------------------------------------------------------

void StudioKimyaTimelinePage::input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed() || !is_visible_in_tree() || key->is_alt_pressed()) {
		return;
	}
	if (key->get_keycode() == Key::SPACE && !key->is_command_or_control_pressed() && !key->is_shift_pressed() && !key->is_meta_pressed()) {
		if (StudioUI::space_plays(this)) {
			accept_event();
			get_viewport()->set_input_as_handled(); // So a focused button isn't clicked too.
			if (!key->is_echo()) {
				_play_pressed();
			}
		}
		return;
	}
	if ((key->get_keycode() == Key::LEFT || key->get_keycode() == Key::RIGHT) && !key->is_command_or_control_pressed() && !key->is_shift_pressed() && !key->is_meta_pressed()) {
		// Not while typing (LineEdit, TextEdit, StudioDragNumber, CodeEdit, a rename box), in a list or slider, or with a dialog open.
		if (StudioUI::arrow_steps(this)) {
			accept_event();
			get_viewport()->set_input_as_handled();
			_step_frame(key->get_keycode() == Key::LEFT ? -1 : 1);
		}
		return;
	}
	if (key->get_keycode() == Key::F && !key->is_command_or_control_pressed() && !key->is_shift_pressed() && !key->is_meta_pressed()) {
		if (StudioUI::space_plays(this)) { // Not while typing or in a dialog.
			get_viewport()->set_input_as_handled();
			if (!key->is_echo()) {
				_set_fullscreen(!fullscreen);
			}
		}
		return;
	}
	if (fullscreen) {
		if (key->get_keycode() == Key::ESCAPE) {
			get_viewport()->set_input_as_handled();
			_set_fullscreen(false);
		}
		return; // Nothing is edited while only the picture shows.
	}
	Control *focus = get_viewport()->gui_get_focus_owner();
	if (Object::cast_to<LineEdit>(focus) || Object::cast_to<TextEdit>(focus) || Object::cast_to<StudioDragNumber>(focus) || (focus && focus != this && !is_ancestor_of(focus))) {
		return;
	}
	const Key code = key->get_keycode();
	const bool command = key->is_command_or_control_pressed();
	const bool shift = key->is_shift_pressed();
	const bool undo = command && !shift && code == Key::Z;
	const bool redo = command && ((shift && code == Key::Z) || (!shift && code == Key::Y));
	const bool split = command && !shift && code == Key::B;
	const bool tool = !command && !shift && (code == Key::A || code == Key::B || code == Key::S);
	const bool clip_keys = command && !shift && (code == Key::C || code == Key::X || code == Key::V || code == Key::D);
	const bool plain = !command && (code == Key::M || code == Key::KEY_DELETE || code == Key::BACKSPACE);
	if (!undo && !redo && !split && !clip_keys && !plain && !tool) {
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
	} else if (tool) {
		if (code == Key::S) {
			_snapping_toggled(!bool(data.get("snapping", true)));
		} else {
			_set_blade(code == Key::B);
		}
	} else if (clip_keys) {
		if (code == Key::C) {
			_copy();
		} else if (code == Key::X) {
			_cut();
		} else if (code == Key::V) {
			_paste(String(), time);
		} else {
			_duplicate();
		}
	} else if (code == Key::M) {
		_marker_pressed();
	} else {
		_delete_pressed();
	}
}

// Moves the preview out of its window into a host that fills the page, and hides everything else.
void StudioKimyaTimelinePage::_set_fullscreen(bool p_fullscreen) {
	if (fullscreen == p_fullscreen) {
		return;
	}
	fullscreen = p_fullscreen;
	if (fullscreen) {
		fullscreen_hidden.clear();
		for (int i = 0; i < get_child_count(); i++) {
			Control *child = Object::cast_to<Control>(get_child(i));
			if (child && child != fullscreen_host && child->is_visible()) {
				child->hide();
				fullscreen_hidden.push_back(child);
			}
		}
		viewer_home = viewer_frame->get_parent();
		viewer_home->remove_child(viewer_frame);
		fullscreen_host->add_child(viewer_frame);
		fullscreen_host->show();
	} else {
		fullscreen_host->hide();
		fullscreen_host->remove_child(viewer_frame);
		viewer_home->add_child(viewer_frame);
		Object::cast_to<Control>(viewer_frame)->set_anchors_and_offsets_preset(PRESET_FULL_RECT);
		for (Control *child : fullscreen_hidden) {
			child->show();
		}
		fullscreen_hidden.clear();
	}
	if (fullscreen_callback.is_valid()) {
		fullscreen_callback.call(fullscreen);
	}
}

void StudioKimyaTimelinePage::_notification(int p_what) {
	if (p_what == NOTIFICATION_VISIBILITY_CHANGED) {
		if (is_visible_in_tree()) {
			_refresh_view();
		} else {
			compositor->set_live(false);
			if (fullscreen) {
				callable_mp(this, &StudioKimyaTimelinePage::_set_fullscreen).call_deferred(false);
			}
			if (playing) {
				_play_pressed(); // Pause, so the audio doesn't play on behind another tab.
			}
			mixer->stop();
		}
	} else if (p_what == NOTIFICATION_PROCESS && is_visible_in_tree()) {
		if (history_pending && !Input::get_singleton()->is_mouse_button_pressed(MouseButton::LEFT)) {
			_commit_history(); // A whole drag is one undo step.
		}
		if (tracks->get_selected_clip() != inspected) {
			_refresh_inspector();
		}
		const int generation = StudioKimyaVideo::poll();
		if (generation != video_generation) {
			video_generation = generation;
			compositor->rebuild(); // A converted video can be shown now.
			_apply_preview();
		}
		if (!playing) {
			if (scrub_left > 0.0) {
				scrub_left -= get_process_delta_time();
				if (scrub_left <= 0.0) {
					mixer->stop();
				}
			}
			return;
		}
		clock += get_process_delta_time();
		double heard = 0.0;
		if (mixer->heard_time(heard) && Math::abs(heard - clock) > 0.08 && Math::abs(heard - clock) < 0.5) {
			clock = heard; // The audio is what you sync to.
		}
		if (clock >= _length()) {
			_stop_pressed();
			return;
		}
		mixer->sync(data, clock);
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
	_button(toolbar, TTR("+ Add Clip"), TTR("Add this shot at the end of the selected video track."), callable_mp(this, &StudioKimyaTimelinePage::_add_clip_pressed));
	_button(toolbar, TTR("+ New Shot Clip"), TTR("Make a new shot and put it at the end of the selected video track."), callable_mp(this, &StudioKimyaTimelinePage::_new_shot_pressed));
	toolbar->add_child(memnew(VSeparator));
	_button(toolbar, TTR("+ Video Track"), TTR("A new video track on top."), callable_mp(this, &StudioKimyaTimelinePage::_add_track_pressed).bind("video"));
	_button(toolbar, TTR("+ Audio Track"), TTR("A new audio track."), callable_mp(this, &StudioKimyaTimelinePage::_add_track_pressed).bind("audio"));
	_button(toolbar, TTR("+ Add Media..."), TTR("Put a video, image or audio file on the selected track at the playhead."), callable_mp(this, &StudioKimyaTimelinePage::_add_audio_pressed));
	toolbar->add_child(memnew(VSeparator));
	const auto toggle = [&](const String &p_text, const String &p_tooltip, bool p_on) {
		Button *button = memnew(Button);
		button->set_text(p_text);
		button->set_tooltip_text(p_tooltip);
		button->set_toggle_mode(true);
		button->set_pressed_no_signal(p_on);
		toolbar->add_child(button);
		return button;
	};
	select_button = toggle(String::utf8("↖"), TTR("Selection tool (A)."), true);
	select_button->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaTimelinePage::_set_blade).bind(false));
	blade_button = toggle(String::utf8("✂"), TTR("Blade tool: click a clip to cut it (B)."), false);
	blade_button->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaTimelinePage::_set_blade).bind(true));
	snap_button = toggle(String::utf8("⌗"), TTR("Snapping to the playhead, clip edges and markers (S)."), true);
	snap_button->connect(SceneStringName(toggled), callable_mp(this, &StudioKimyaTimelinePage::_snapping_toggled));
	link_button = toggle(String::utf8("∞"), TTR("Linked selection: linked video and audio are edited together."), true);
	link_button->connect(SceneStringName(toggled), callable_mp(this, &StudioKimyaTimelinePage::_link_toggled));
	toolbar->add_child(memnew(VSeparator));
	_button(toolbar, TTR("Delete"), TTR("Remove the selected clip or beat marker (Delete)."), callable_mp(this, &StudioKimyaTimelinePage::_delete_pressed));
	_button(toolbar, TTR("Split at Playhead"), TTR("Split the clip under the playhead in two (Ctrl+B)."), callable_mp(this, &StudioKimyaTimelinePage::_split_pressed));
	_button(toolbar, TTR("+ Marker"), TTR("A beat marker at the playhead (M)."), callable_mp(this, &StudioKimyaTimelinePage::_marker_pressed));
	status_label = memnew(Label);
	status_label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	status_label->set_mouse_filter(MOUSE_FILTER_PASS);
	status_label->add_theme_color_override(SceneStringName(font_color), Color(1.0, 0.8, 0.45));
	add_child(status_label);

	// Preview and settings on top, the tracks across the bottom: free sub-windows.
	dock = memnew(StudioKimyaDock);
	dock->setup("timeline", Callable());
	add_child(dock);
	fullscreen_host = memnew(VBoxContainer);
	fullscreen_host->set_v_size_flags(SIZE_EXPAND_FILL);
	fullscreen_host->hide();
	add_child(fullscreen_host);

	viewer_frame = memnew(AspectRatioContainer);
	viewer_frame->set_ratio(16.0 / 9.0);
	viewer_frame->set_h_size_flags(SIZE_EXPAND_FILL);
	viewer_frame->set_v_size_flags(SIZE_EXPAND_FILL);
	compositor = memnew(StudioKimyaCompositor);
	add_child(compositor);
	picture = memnew(TextureRect);
	picture->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
	picture->set_stretch_mode(TextureRect::STRETCH_KEEP_ASPECT_CENTERED);
	picture->set_mouse_filter(MOUSE_FILTER_IGNORE);
	picture->set_texture(compositor->get_texture());
	viewer_frame->add_child(picture);

	ScrollContainer *side_scroll = memnew(ScrollContainer);
	side_scroll->set_custom_minimum_size(Size2(140, 0) * EDSCALE);
	VBoxContainer *side = memnew(VBoxContainer);
	side->set_h_size_flags(SIZE_EXPAND_FILL);
	side_scroll->add_child(side);
	clip_label = _label(side, String());
	clip_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	inspector = memnew(StudioKimyaClipInspector);
	inspector->set_changed_callback(callable_mp(this, &StudioKimyaTimelinePage::_inspector_changed));
	side->add_child(inspector);

	// Tempo and beats, opened from the ruler's Beats label.
	beats_popup = memnew(PopupPanel);
	add_child(beats_popup);
	VBoxContainer *beats = memnew(VBoxContainer);
	beats_popup->add_child(beats);
	_label(beats, TTR("BPM:"));
	bpm_spin = memnew(StudioDragNumber);
	bpm_spin->set_min(1);
	bpm_spin->set_max(999);
	bpm_spin->set_step(0.01);
	bpm_spin->set_default_value(120.0);
	bpm_spin->set_value_no_signal(120.0);
	bpm_spin->set_custom_minimum_size(Size2(160, 0) * EDSCALE);
	bpm_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioKimyaTimelinePage::_bpm_changed));
	beats->add_child(bpm_spin);
	_button(beats, TTR("Make Beat Grid"), TTR("Replaces the markers with one per beat, starting where the music starts."), callable_mp(this, &StudioKimyaTimelinePage::_grid_pressed));
	_button(beats, TTR("Clear Markers"), TTR("Remove every beat marker."), callable_mp(this, &StudioKimyaTimelinePage::_clear_markers_pressed));
	snap_check = memnew(CheckBox);
	snap_check->set_text(TTR("Snap to Beats"));
	snap_check->set_pressed_no_signal(true);
	snap_check->set_tooltip_text(TTR("While snapping is on, moving and trimming clips also snaps to beat markers."));
	snap_check->connect(SceneStringName(toggled), callable_mp(this, &StudioKimyaTimelinePage::_snap_toggled));
	beats->add_child(snap_check);

	tracks = memnew(StudioKimyaTracks);
	tracks->set_callbacks(callable_mp(this, &StudioKimyaTimelinePage::_scrub), callable_mp(this, &StudioKimyaTimelinePage::_tracks_changed), callable_mp(this, &StudioKimyaTimelinePage::_open_clip), callable_mp(this, &StudioKimyaTimelinePage::_show_menu), callable_mp(this, &StudioKimyaTimelinePage::_clip_resized), callable_mp(this, &StudioKimyaTimelinePage::_ask_rename));
	tracks->set_beats_callback(callable_mp(this, &StudioKimyaTimelinePage::_show_beats));
	// "clip_inspector" is new, so a layout saved before it falls back to this one.
	dock->add_panel("preview", TTR("Preview"), viewer_frame, Rect2(0, 0, 0.72, 0.58));
	dock->add_panel("clip_inspector", TTR("Clip Inspector"), side_scroll, Rect2(0.72, 0, 0.28, 1));
	dock->add_panel("tracks", TTR("Tracks"), tracks, Rect2(0, 0.58, 0.72, 0.42));
	dock->load();

	mixer = memnew(StudioKimyaMixer);
	add_child(mixer);
	menu = memnew(PopupMenu);
	menu->connect("id_pressed", callable_mp(this, &StudioKimyaTimelinePage::_menu_pressed));
	add_child(menu);
	rename_dialog = memnew(ConfirmationDialog);
	rename_dialog->set_title(TTR("Rename Track"));
	rename_edit = memnew(LineEdit);
	rename_dialog->add_child(rename_edit);
	rename_dialog->register_text_enter(rename_edit);
	rename_dialog->connect("confirmed", callable_mp(this, &StudioKimyaTimelinePage::_renamed));
	add_child(rename_dialog);
	audio_dialog = memnew(EditorFileDialog);
	audio_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_FILE);
	audio_dialog->set_access(FileDialog::ACCESS_FILESYSTEM);
	audio_dialog->add_filter("*.mp4, *.mov, *.webm, *.mkv, *.ogv, *.png, *.jpg, *.jpeg, *.webp, *.wav, *.ogg, *.mp3", TTR("Media"));
	audio_dialog->set_title(TTR("Add Media"));
	audio_dialog->connect("file_selected", callable_mp(this, &StudioKimyaTimelinePage::_audio_chosen));
	add_child(audio_dialog);

	set_process(true);
	set_process_input(true);

#ifdef DEBUG_ENABLED
	const String failures = StudioKimyaSequence::self_test();
	if (!failures.is_empty()) {
		ERR_PRINT("Kimya timeline self-test failed: " + failures);
	}
#endif
}
