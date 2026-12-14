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

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/math/math_funcs.h"
#include "core/object/class_db.h"
#include "core/object/method_bind.h"
#include "core/os/os.h"
#include "core/templates/hash_set.h"
#include "core/templates/list.h"
#include "core/templates/vector.h"
#include "editor/plugins/studio_kimya_video.h"
#include "scene/audio/audio_stream_player.h"

static constexpr int SEQUENCE_SCHEMA_VERSION = 2;
static constexpr int MAX_BEATS = 20000;
static constexpr double EPSILON = 1e-6;

static double _number(const Dictionary &p_data, const char *p_key, double p_default) {
	const Variant value = p_data.get(p_key, Variant());
	if (value.get_type() != Variant::INT && value.get_type() != Variant::FLOAT) {
		return p_default;
	}
	const double number = value;
	return Math::is_nan(number) || Math::is_inf(number) ? p_default : number;
}

static String _text(const Dictionary &p_data, const char *p_key, const String &p_default = String()) {
	const Variant value = p_data.get(p_key, Variant());
	return value.get_type() == Variant::STRING ? String(value) : p_default;
}

static bool _flag(const Dictionary &p_data, const char *p_key, bool p_default) {
	const Variant value = p_data.get(p_key, Variant());
	return value.get_type() == Variant::BOOL ? bool(value) : p_default;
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

static Dictionary _track(const String &p_id, const String &p_type, const String &p_name) {
	Dictionary track;
	track["id"] = p_id;
	track["type"] = p_type;
	track["name"] = p_name;
	track["mute"] = false;
	track["solo"] = false;
	return track;
}

static Dictionary _clip(const String &p_id, const String &p_track, const String &p_kind, const String &p_path, double p_start, double p_in, double p_out) {
	Dictionary clip;
	clip["id"] = p_id;
	clip["track"] = p_track;
	clip["kind"] = p_kind;
	clip["path"] = p_path;
	clip["start_sec"] = p_start;
	clip["in_sec"] = p_in;
	clip["out_sec"] = p_out;
	return clip;
}

Dictionary StudioKimyaSequence::get_default() {
	Dictionary data;
	data["schema_version"] = SEQUENCE_SCHEMA_VERSION;
	data["bpm"] = 120.0;
	data["snap_to_beats"] = true;
	data["beat_markers"] = Array();
	Array tracks;
	tracks.push_back(_track("v1", "video", "V1"));
	tracks.push_back(_track("a1", "audio", "Music"));
	data["tracks"] = tracks;
	data["clips"] = Array();
	return data;
}

// Schema 1: clips one after another, and one music file at audio_offset_sec.
static void _migrate(Dictionary &r_data) {
	Array tracks;
	tracks.push_back(_track("v1", "video", "V1"));
	tracks.push_back(_track("a1", "audio", "Music"));
	Array clips;
	double start = 0.0;
	const Array source = _array(r_data, "clips");
	for (int i = 0; i < source.size(); i++) {
		if (source[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary old = source[i];
		const double in = MAX(0.0, _number(old, "in_sec", 0.0));
		const double out = MAX(in + StudioKimyaSequence::MIN_CLIP, _number(old, "out_sec", in + 5.0));
		clips.push_back(_clip(_text(old, "id"), "v1", "shot", _text(old, "shot_path"), start, in, out));
		start += out - in;
	}
	const String audio = _text(r_data, "audio_path");
	if (!audio.is_empty()) {
		const double offset = _number(r_data, "audio_offset_sec", 0.0);
		const double in = MAX(0.0, -offset);
		const double length = StudioKimyaSequence::media_length(audio);
		const double out = length > 0.0 ? length : in + MAX(start, 60.0); // Unknown: long enough to cover the clips.
		Dictionary clip = _clip("clip_music", "a1", "audio", audio, MAX(0.0, offset), in, MAX(out, in + StudioKimyaSequence::MIN_CLIP));
		if (length > 0.0) {
			clip["source_sec"] = length;
		}
		clips.push_back(clip);
	}
	r_data["tracks"] = tracks;
	r_data["clips"] = clips;
	r_data.erase("audio_path");
	r_data.erase("audio_offset_sec");
}

Dictionary StudioKimyaSequence::normalize(const Dictionary &p_data) {
	Dictionary data = p_data.duplicate(true);
	if (data.get("tracks", Variant()).get_type() != Variant::ARRAY) {
		_migrate(data);
	}
	data["schema_version"] = SEQUENCE_SCHEMA_VERSION;
	data["bpm"] = CLAMP(_number(data, "bpm", 120.0), 1.0, 999.0);
	data["snap_to_beats"] = _flag(data, "snap_to_beats", true);
	data["beat_markers"] = _sorted_markers(_array(data, "beat_markers"));

	const Array source_tracks = _array(data, "tracks");
	Array tracks;
	HashSet<String> track_ids;
	for (int i = 0; i < source_tracks.size(); i++) {
		if (source_tracks[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary track = Dictionary(source_tracks[i]).duplicate();
		const String id = _text(track, "id");
		const String type = _text(track, "type");
		if (id.is_empty() || track_ids.has(id) || (type != "video" && type != "audio")) {
			continue;
		}
		track_ids.insert(id);
		track["name"] = _text(track, "name", id.to_upper());
		track["mute"] = _flag(track, "mute", false);
		track["solo"] = _flag(track, "solo", false);
		tracks.push_back(track);
	}
	data["tracks"] = tracks;
	for (const char *type : { "video", "audio" }) {
		if (first_track(data, type).is_empty()) {
			add_track(data, type);
		}
	}

	const Array source = _array(data, "clips");
	Array clips;
	data["clips"] = clips;
	HashSet<String> ids;
	PackedStringArray order;
	for (int i = 0; i < source.size(); i++) {
		if (source[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary clip = Dictionary(source[i]).duplicate();
		String id = _text(clip, "id");
		if (id.is_empty() || ids.has(id)) {
			id = make_clip_id(data);
			for (int n = 2; ids.has(id); n++) {
				id = "clip_x" + itos(n);
			}
		}
		ids.insert(id);
		clip["id"] = id;
		String kind = _text(clip, "kind", "shot");
		if (kind != "shot" && kind != "video" && kind != "audio") {
			kind = "shot";
		}
		clip["kind"] = kind;
		clip["path"] = _text(clip, "path");
		String track = _text(clip, "track");
		const int track_index = find_track(data, track);
		if (track_index < 0 || String(Dictionary(tracks[track_index])["type"]) != track_type_for(kind)) {
			track = first_track(data, track_type_for(kind));
		}
		clip["track"] = track;
		clip["start_sec"] = MAX(0.0, _number(clip, "start_sec", 0.0));
		const double in = MAX(0.0, _number(clip, "in_sec", 0.0));
		clip["in_sec"] = in;
		clip["out_sec"] = MAX(in + MIN_CLIP, _number(clip, "out_sec", in + 5.0));
		clips.push_back(clip);
		order.push_back(id);
	}
	for (const String &id : order) {
		overwrite(data, id); // A later clip wins an overlap in the file.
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
	if (FileAccess::exists(PATH) && !FileAccess::exists(BACKUP_PATH)) {
		const Variant old = JSON::parse_string(FileAccess::get_file_as_string(PATH));
		if (old.get_type() == Variant::DICTIONARY && !Dictionary(old).has("tracks") && DirAccess::copy_absolute(PATH, BACKUP_PATH) != OK) {
			return vformat(TTR("Couldn't back up the old timeline to %s, so it wasn't replaced."), BACKUP_PATH);
		}
	}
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

String StudioKimyaSequence::kind_of_file(const String &p_path) {
	const String extension = p_path.get_extension().to_lower();
	if (extension == "wav" || extension == "ogg" || extension == "mp3") {
		return "audio";
	}
	if (extension == "ogv" || extension == "mp4" || extension == "mov" || extension == "webm") {
		return "video";
	}
	return String();
}

Ref<AudioStream> StudioKimyaSequence::load_audio(const String &p_path) {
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

double StudioKimyaSequence::media_length(const String &p_path) {
	const String kind = kind_of_file(p_path);
	if (kind == "audio") {
		const Ref<AudioStream> stream = load_audio(p_path);
		return stream.is_valid() ? double(stream->get_length()) : 0.0;
	}
	if (kind != "video" || !FileAccess::exists(p_path)) {
		return 0.0;
	}
	// FFmpeg prints "Duration: 00:01:02.50" for its input (and then fails for want of an output).
	List<String> args;
	args.push_back("-hide_banner");
	args.push_back("-i");
	args.push_back(ProjectSettings::get_singleton()->globalize_path(p_path));
	String output;
	int exit_code = 0;
	if (OS::get_singleton()->execute(StudioKimyaFFmpeg::get_executable(), args, &output, &exit_code, true) != OK) {
		return 0.0;
	}
	const int at = output.find("Duration: ");
	if (at < 0) {
		return 0.0;
	}
	const PackedStringArray parts = output.substr(at + 10, 11).split(":");
	return parts.size() == 3 ? parts[0].to_float() * 3600.0 + parts[1].to_float() * 60.0 + parts[2].to_float() : 0.0;
}

double StudioKimyaSequence::clip_length(const Dictionary &p_clip) {
	return MAX(MIN_CLIP, double(p_clip.get("out_sec", 0.0)) - double(p_clip.get("in_sec", 0.0)));
}

double StudioKimyaSequence::clip_end(const Dictionary &p_clip) {
	return double(p_clip.get("start_sec", 0.0)) + clip_length(p_clip);
}

double StudioKimyaSequence::total_length(const Dictionary &p_data) {
	const Array clips = _array(p_data, "clips");
	double end = 0.0;
	for (int i = 0; i < clips.size(); i++) {
		end = MAX(end, clip_end(clips[i]));
	}
	return end;
}

double StudioKimyaSequence::picture_length(const Dictionary &p_data) {
	const Array clips = _array(p_data, "clips");
	double end = 0.0;
	for (int i = 0; i < clips.size(); i++) {
		const Dictionary clip = clips[i];
		if (String(clip.get("kind", "shot")) != "audio") {
			end = MAX(end, clip_end(clip));
		}
	}
	return end;
}

int StudioKimyaSequence::find_clip(const Dictionary &p_data, const String &p_id) {
	const Array clips = _array(p_data, "clips");
	for (int i = 0; i < clips.size(); i++) {
		if (String(Dictionary(clips[i]).get("id", String())) == p_id) {
			return i;
		}
	}
	return -1;
}

int StudioKimyaSequence::find_track(const Dictionary &p_data, const String &p_id) {
	const Array tracks = _array(p_data, "tracks");
	for (int i = 0; i < tracks.size(); i++) {
		if (String(Dictionary(tracks[i]).get("id", String())) == p_id) {
			return i;
		}
	}
	return -1;
}

String StudioKimyaSequence::first_track(const Dictionary &p_data, const String &p_type) {
	const Array tracks = _array(p_data, "tracks");
	for (int i = 0; i < tracks.size(); i++) {
		const Dictionary track = tracks[i];
		if (String(track.get("type", String())) == p_type) {
			return track.get("id", String());
		}
	}
	return String();
}

String StudioKimyaSequence::track_type_for(const String &p_kind) {
	return p_kind == "audio" ? "audio" : "video";
}

bool StudioKimyaSequence::is_audible(const Dictionary &p_data, const String &p_track_id) {
	const int index = find_track(p_data, p_track_id);
	if (index < 0) {
		return false;
	}
	const Array tracks = _array(p_data, "tracks");
	const Dictionary track = tracks[index];
	if (bool(track.get("mute", false))) {
		return false;
	}
	if (bool(track.get("solo", false))) {
		return true;
	}
	for (int i = 0; i < tracks.size(); i++) {
		const Dictionary other = tracks[i];
		if (bool(other.get("solo", false)) && String(other.get("type", String())) == String(track.get("type", String()))) {
			return false;
		}
	}
	return true;
}

int StudioKimyaSequence::video_clip_at(const Dictionary &p_data, double p_time, double &r_source_time) {
	r_source_time = 0.0;
	const double length = picture_length(p_data);
	const double time = length > 0.0 && p_time >= length - EPSILON && p_time <= length + EPSILON ? length - 1e-4 : p_time;
	const Array tracks = _array(p_data, "tracks");
	const Array clips = _array(p_data, "clips");
	for (int t = 0; t < tracks.size(); t++) {
		const Dictionary track = tracks[t];
		const String id = track.get("id", String());
		if (String(track.get("type", String())) != "video" || !is_audible(p_data, id)) {
			continue;
		}
		for (int i = 0; i < clips.size(); i++) {
			const Dictionary clip = clips[i];
			const double start = clip.get("start_sec", 0.0);
			// The tiny bias puts a frame on a cut into the clip that starts there.
			if (String(clip.get("track", String())) == id && time >= start - EPSILON && time < clip_end(clip) - EPSILON) {
				r_source_time = double(clip.get("in_sec", 0.0)) + MAX(0.0, time - start);
				return i;
			}
		}
	}
	return -1;
}

bool StudioKimyaSequence::is_free(const Dictionary &p_data, const String &p_track_id, double p_start, double p_end) {
	const Array clips = _array(p_data, "clips");
	for (int i = 0; i < clips.size(); i++) {
		const Dictionary clip = clips[i];
		if (String(clip.get("track", String())) == p_track_id && double(clip.get("start_sec", 0.0)) < p_end - EPSILON && clip_end(clip) > p_start + EPSILON) {
			return false;
		}
	}
	return true;
}

String StudioKimyaSequence::make_clip_id(const Dictionary &p_data) {
	for (int n = 1;; n++) {
		const String id = "clip_" + itos(n);
		if (find_clip(p_data, id) < 0) {
			return id;
		}
	}
}

String StudioKimyaSequence::add_track(Dictionary &r_data, const String &p_type) {
	Array tracks = _array(r_data, "tracks");
	const bool video = p_type == "video";
	int n = 1;
	while (find_track(r_data, (video ? "v" : "a") + itos(n)) >= 0) {
		n++;
	}
	const String id = (video ? "v" : "a") + itos(n);
	const Dictionary track = _track(id, video ? "video" : "audio", video ? "V" + itos(n) : "Audio " + itos(n));
	// A new video track goes on top; a new audio track at the bottom.
	if (video) {
		tracks.insert(0, track);
	} else {
		tracks.push_back(track);
	}
	r_data["tracks"] = tracks;
	return id;
}

void StudioKimyaSequence::overwrite(Dictionary &r_data, const String &p_id) {
	const int index = find_clip(r_data, p_id);
	if (index < 0) {
		return;
	}
	const Array clips = _array(r_data, "clips");
	const Dictionary keep = clips[index];
	const String track = keep.get("track", String());
	const double start = keep.get("start_sec", 0.0);
	const double end = clip_end(keep);
	Array result;
	for (int i = 0; i < clips.size(); i++) {
		Dictionary clip = clips[i];
		const double from = clip.get("start_sec", 0.0);
		const double to = clip_end(clip);
		if (i == index || String(clip.get("track", String())) != track || to <= start + EPSILON || from >= end - EPSILON) {
			result.push_back(clip);
			continue;
		}
		const double in = clip.get("in_sec", 0.0);
		const double out = clip.get("out_sec", 0.0);
		const bool left = start - from >= MIN_CLIP;
		const bool right = to - end >= MIN_CLIP;
		if (right) {
			Dictionary rest = clip.duplicate(true);
			rest["start_sec"] = end;
			rest["in_sec"] = in + (end - from);
			rest["out_sec"] = out;
			if (left) {
				rest["id"] = make_clip_id(r_data); // Only one clip can reach past both sides.
			}
			if (left) {
				clip["out_sec"] = in + (start - from);
				result.push_back(clip);
			}
			result.push_back(rest);
		} else if (left) {
			clip["out_sec"] = in + (start - from);
			result.push_back(clip);
		}
	}
	r_data["clips"] = result;
}

int StudioKimyaSequence::split_clip(Dictionary &r_data, int p_index, double p_time, String &r_error) {
	r_error = String();
	Array clips = _array(r_data, "clips");
	if (p_index < 0 || p_index >= clips.size()) {
		r_error = TTR("Put the playhead over a clip to split it.");
		return -1;
	}
	Dictionary first = clips[p_index];
	const double at = p_time - double(first.get("start_sec", 0.0));
	if (at < MIN_CLIP || clip_length(first) - at < MIN_CLIP) {
		r_error = TTR("The playhead is outside the clip or on its edge: move it into the clip to split it.");
		return -1;
	}
	Dictionary second = first.duplicate(true);
	const double cut = double(first.get("in_sec", 0.0)) + at;
	second["id"] = make_clip_id(r_data);
	second["start_sec"] = p_time;
	second["in_sec"] = cut;
	first["out_sec"] = cut;
	clips.insert(p_index + 1, second);
	return p_index + 1;
}

double StudioKimyaSequence::shot_out(const Dictionary &p_data, const String &p_shot_path) {
	const Array clips = _array(p_data, "clips");
	double out = 0.0;
	for (int i = 0; i < clips.size(); i++) {
		const Dictionary clip = clips[i];
		if (String(clip.get("kind", "shot")) == "shot" && String(clip.get("path", String())) == p_shot_path) {
			out = MAX(out, double(clip.get("out_sec", 0.0)));
		}
	}
	return out;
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

String StudioKimyaSequence::self_test() {
	PackedStringArray failures;
	const auto check = [&](bool p_ok, const char *p_what) {
		if (!p_ok) {
			failures.push_back(p_what);
		}
	};
	// Schema 1 moves onto V1.
	Dictionary old;
	Array old_clips;
	for (int i = 0; i < 2; i++) {
		Dictionary clip;
		clip["id"] = "clip_" + itos(i + 1);
		clip["shot_path"] = "res://shots/a.json";
		clip["in_sec"] = 0.0;
		clip["out_sec"] = 4.0;
		old_clips.push_back(clip);
	}
	old["clips"] = old_clips;
	Dictionary data = normalize(old);
	check(Array(data["clips"]).size() == 2 && Math::is_equal_approx(total_length(data), 8.0), "an old timeline keeps its clips in a row");
	// Overwriting the middle of a clip leaves both ends.
	Array clips = data["clips"];
	clips.push_back(_clip("clip_9", "v1", "shot", "res://shots/b.json", 1.0, 0.0, 2.0));
	overwrite(data, "clip_9");
	double source = 0.0;
	const int at = video_clip_at(data, 3.5, source);
	check(Array(data["clips"]).size() == 4 && at >= 0 && Math::is_equal_approx(source, 3.5), "overwrite splits the clip underneath");
	// A muted track isn't the picture.
	Dictionary track = Array(data["tracks"])[0];
	track["mute"] = true;
	check(video_clip_at(data, 0.5, source) < 0, "a muted video track is hidden");
	return String(", ").join(failures);
}

// ---------------------------------------------------------------------------------------------
// StudioKimyaMixer.

void StudioKimyaMixer::sync(const Dictionary &p_data, double p_time) {
	const bool jumped = last_time < 0.0 || Math::abs(p_time - last_time) > 0.25;
	last_time = p_time;
	const Array clips = _array(p_data, "clips");
	HashSet<String> sounding;
	for (int i = 0; i < clips.size(); i++) {
		const Dictionary clip = clips[i];
		const double start = clip.get("start_sec", 0.0);
		if (String(clip.get("kind", String())) != "audio" || p_time < start - EPSILON || p_time >= StudioKimyaSequence::clip_end(clip) || !StudioKimyaSequence::is_audible(p_data, clip.get("track", String()))) {
			continue;
		}
		const String path = clip.get("path", String());
		if (!streams.has(path)) {
			streams[path] = StudioKimyaSequence::load_audio(path);
		}
		const Ref<AudioStream> stream = streams[path];
		if (stream.is_null()) {
			continue;
		}
		const double origin = start - double(clip.get("in_sec", 0.0));
		const double at = MAX(0.0, p_time - origin);
		const double length = stream->get_length(); // 0 means unknown, which must not stop it from starting.
		if (length > 0.0 && at >= length) {
			continue;
		}
		const String id = clip.get("id", String());
		if (!voices.has(id)) {
			Voice voice;
			voice.player = memnew(AudioStreamPlayer);
			add_child(voice.player);
			voices[id] = voice;
		}
		Voice &voice = voices[id];
		const bool moved = !Math::is_equal_approx(voice.origin, origin) || voice.player->get_stream() != stream;
		voice.origin = origin;
		if (moved) {
			voice.player->set_stream(stream);
		}
		if (jumped || moved || !voice.player->is_playing()) {
			voice.player->play(at);
		}
		sounding.insert(id);
	}
	for (KeyValue<String, Voice> &E : voices) {
		if (!sounding.has(E.key) && E.value.player->is_playing()) {
			E.value.player->stop();
		}
	}
}

bool StudioKimyaMixer::heard_time(double &r_time) const {
	for (const KeyValue<String, Voice> &E : voices) {
		if (E.value.player->is_playing()) {
			r_time = E.value.origin + E.value.player->get_playback_position();
			return true;
		}
	}
	return false;
}

void StudioKimyaMixer::stop() {
	for (KeyValue<String, Voice> &E : voices) {
		E.value.player->stop();
	}
	last_time = -1.0;
}

void StudioKimyaMixer::forget() {
	stop();
	for (KeyValue<String, Voice> &E : voices) {
		E.value.player->queue_free();
	}
	voices.clear();
	streams.clear();
}
