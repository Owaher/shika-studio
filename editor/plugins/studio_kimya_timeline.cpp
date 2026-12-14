/**************************************************************************/
/*  studio_kimya_timeline.cpp                                             */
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

#include "studio_kimya_timeline.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/math/math_funcs.h"
#include "core/templates/hash_set.h"
#include "core/templates/vector.h"

static constexpr int SEQUENCE_SCHEMA_VERSION = 1;
static constexpr int MAX_BEATS = 20000;

static double _number(const Dictionary &p_data, const char *p_key, double p_default) {
	const Variant value = p_data.get(p_key, Variant());
	if (value.get_type() != Variant::INT && value.get_type() != Variant::FLOAT) {
		return p_default;
	}
	const double number = value;
	return Math::is_nan(number) || Math::is_inf(number) ? p_default : number;
}

static Array _array(const Dictionary &p_data, const char *p_key) {
	const Variant value = p_data.get(p_key, Variant());
	return value.get_type() == Variant::ARRAY ? Array(value) : Array();
}

static Array _sorted_markers(const Array &p_markers) {
	Vector<double> times;
	for (int i = 0; i < p_markers.size(); i++) {
		if (p_markers[i].get_type() == Variant::INT || p_markers[i].get_type() == Variant::FLOAT) {
			times.push_back(MAX(0.0, double(p_markers[i])));
		}
	}
	times.sort();
	Array markers;
	for (const double t : times) {
		if (markers.is_empty() || t - double(markers[markers.size() - 1]) > 0.001) {
			markers.push_back(t);
		}
	}
	return markers;
}

Dictionary StudioKimyaSequence::get_default() {
	Dictionary data;
	data["schema_version"] = SEQUENCE_SCHEMA_VERSION;
	data["audio_path"] = "";
	data["audio_offset_sec"] = 0.0;
	data["bpm"] = 120.0;
	data["snap_to_beats"] = true;
	data["beat_markers"] = Array();
	data["clips"] = Array();
	return data;
}

Dictionary StudioKimyaSequence::normalize(const Dictionary &p_data) {
	Dictionary data = p_data.duplicate(true);
	data["schema_version"] = SEQUENCE_SCHEMA_VERSION;
	if (data.get("audio_path", Variant()).get_type() != Variant::STRING) {
		data["audio_path"] = "";
	}
	data["audio_offset_sec"] = _number(data, "audio_offset_sec", 0.0);
	data["bpm"] = CLAMP(_number(data, "bpm", 120.0), 1.0, 999.0);
	const Variant snap = data.get("snap_to_beats", true);
	data["snap_to_beats"] = snap.get_type() == Variant::BOOL ? bool(snap) : true;
	data["beat_markers"] = _sorted_markers(_array(data, "beat_markers"));

	const Array source = _array(data, "clips");
	Array clips;
	data["clips"] = clips;
	HashSet<String> ids;
	for (int i = 0; i < source.size(); i++) {
		if (source[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary clip = Dictionary(source[i]).duplicate();
		String id = clip.get("id", String());
		if (id.is_empty() || ids.has(id)) {
			id = make_clip_id(data);
		}
		ids.insert(id);
		clip["id"] = id;
		if (clip.get("shot_path", Variant()).get_type() != Variant::STRING) {
			clip["shot_path"] = "";
		}
		const double in = MAX(0.0, _number(clip, "in_sec", 0.0));
		clip["in_sec"] = in;
		clip["out_sec"] = MAX(in + MIN_CLIP, _number(clip, "out_sec", in + 5.0));
		clips.push_back(clip);
	}
	return data;
}

Dictionary StudioKimyaSequence::read(String &r_error) {
	r_error = String();
	if (!FileAccess::exists(PATH)) {
		return get_default();
	}
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(FileAccess::get_file_as_string(PATH)) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		r_error = vformat(TTR("%s can't be read (line %d: %s). Saving replaces it."), PATH, json->get_error_line(), json->get_error_message());
		return get_default();
	}
	return normalize(json->get_data());
}

String StudioKimyaSequence::write(const Dictionary &p_data) {
	DirAccess::make_dir_recursive_absolute("res://data");
	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(PATH, FileAccess::WRITE, &err);
	if (file.is_null()) {
		return vformat(TTR("Couldn't write %s (error %d)."), PATH, err != OK ? err : ERR_CANT_CREATE);
	}
	if (!file->store_string(JSON::stringify(p_data, "\t", false) + "\n")) {
		return vformat(TTR("Couldn't write %s (error %d)."), PATH, ERR_FILE_CANT_WRITE);
	}
	return String();
}

double StudioKimyaSequence::clip_length(const Dictionary &p_clip) {
	return MAX(MIN_CLIP, double(p_clip.get("out_sec", 0.0)) - double(p_clip.get("in_sec", 0.0)));
}

double StudioKimyaSequence::clip_start(const Dictionary &p_data, int p_index) {
	const Array clips = _array(p_data, "clips");
	double start = 0.0;
	for (int i = 0; i < p_index && i < clips.size(); i++) {
		start += clip_length(clips[i]);
	}
	return start;
}

double StudioKimyaSequence::total_length(const Dictionary &p_data) {
	return clip_start(p_data, _array(p_data, "clips").size());
}

int StudioKimyaSequence::resolve(const Dictionary &p_data, double p_time, double &r_shot_time) {
	const Array clips = _array(p_data, "clips");
	double start = 0.0;
	for (int i = 0; i < clips.size(); i++) {
		const Dictionary clip = clips[i];
		const double length = clip_length(clip);
		// The tiny bias puts a frame on a cut into the clip that starts there.
		if (p_time + 1e-6 < start + length || i == clips.size() - 1) {
			r_shot_time = double(clip.get("in_sec", 0.0)) + CLAMP(p_time - start, 0.0, length);
			return i;
		}
		start += length;
	}
	r_shot_time = 0.0;
	return -1;
}

String StudioKimyaSequence::make_clip_id(const Dictionary &p_data) {
	const Array clips = _array(p_data, "clips");
	for (int n = 1;; n++) {
		const String id = "clip_" + itos(n);
		bool used = false;
		for (int i = 0; i < clips.size(); i++) {
			used = used || String(Dictionary(clips[i]).get("id", String())) == id;
		}
		if (!used) {
			return id;
		}
	}
}

int StudioKimyaSequence::split_clip(Dictionary &r_data, double p_time, String &r_error) {
	r_error = String();
	double shot_time = 0.0;
	const int index = resolve(r_data, p_time, shot_time);
	if (index < 0 || p_time < 0.0 || p_time >= total_length(r_data)) {
		r_error = TTR("Put the playhead over a clip to split it.");
		return -1;
	}
	Array clips = r_data["clips"];
	Dictionary first = clips[index];
	const double in = first.get("in_sec", 0.0);
	const double out = first.get("out_sec", 0.0);
	if (shot_time - in < MIN_CLIP || out - shot_time < MIN_CLIP) {
		r_error = TTR("The playhead is on a cut: move it into the clip to split it.");
		return -1;
	}
	Dictionary second = first.duplicate(true);
	second["id"] = make_clip_id(r_data);
	second["in_sec"] = shot_time;
	first["out_sec"] = shot_time;
	clips.insert(index + 1, second);
	return index + 1;
}

double StudioKimyaSequence::snap_to_marker(const Dictionary &p_data, double p_time, double p_range) {
	const Array markers = _array(p_data, "beat_markers");
	double best = p_range;
	double result = p_time;
	for (int i = 0; i < markers.size(); i++) {
		const double distance = Math::abs(double(markers[i]) - p_time);
		if (distance <= best) {
			best = distance;
			result = double(markers[i]);
		}
	}
	return result;
}

Array StudioKimyaSequence::make_beat_grid(double p_bpm, double p_first, double p_end) {
	Array markers;
	const double step = 60.0 / CLAMP(p_bpm, 1.0, 999.0);
	// A negative first beat (music that starts before the timeline) is stepped forward onto it.
	const double first = p_first >= 0.0 ? p_first : p_first + Math::ceil(-p_first / step) * step;
	for (int i = 0; i < MAX_BEATS && first + i * step <= p_end + 1e-6; i++) {
		markers.push_back(first + i * step);
	}
	return markers;
}
