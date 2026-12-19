/**************************************************************************/
/*  studio_kimya_timeline.h                                               */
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

#include "servers/audio/effects/audio_effect_panner.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/vector.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"
#include "scene/main/node.h"
#include "servers/audio/audio_stream.h"

class AudioStreamPlayer;

// The multi-track timeline, res://data/kimya_timeline.json (see KIMYA_SPEC.md, "Timeline, schema 3"):
// {schema_version: 3, snapping, snap_to_beats, bpm, beat_markers: [seconds],
//  tracks: [{id, type: "video" | "audio", name, mute, solo, lock}],
//  clips: [{id, track, kind: "shot" | "video" | "image" | "audio", path, start_sec, in_sec, out_sec, source_sec?, link_id?,
//           keys?: {param: [{t, v, interp}]},                  // t is the clip's source time.
//           transform?, crop?,                                 // Picture clips.
//           volume_on?, volume_db?, pan_on?, pan?}]}.          // Audio clips.
// A clip shows in_sec..out_sec of its shot or file from start_sec; a track's clips never overlap. Video tracks are
// listed top first and composited bottom up. Clips with the same link_id are edited together while Link is on.
namespace StudioKimyaSequence {
inline constexpr const char *PATH = "res://data/kimya_timeline.json";
inline constexpr const char *BACKUP_PATH = "res://data/kimya_timeline.v1.bak.json"; // The single-track file.
inline constexpr const char *BACKUP_V2_PATH = "res://data/kimya_timeline.v2.bak.json"; // Before dB and Transform.
static constexpr double MIN_CLIP = 0.05; // Seconds.
static constexpr double IMAGE_SECONDS = 5.0; // A new image clip.

// An animatable clip property. Sections "transform" and "crop" are stored in the clip's dictionary of that name;
// "volume" and "pan" on the clip itself.
struct ClipParam {
	const char *name; // Also the key track's name.
	const char *section;
	const char *field;
	double def;
	double min;
	double max;
	double step;
};
const ClipParam *clip_param(const String &p_name); // nullptr when there is none.
bool section_on(const Dictionary &p_clip, const String &p_section);
void set_section_on(const Dictionary &p_clip, const String &p_section, bool p_on);
// The key curve at p_source_time, else the stored value.
double param_value(const Dictionary &p_clip, const String &p_name, double p_source_time);
bool param_keyed(const Dictionary &p_clip, const String &p_name);
bool has_key_at(const Dictionary &p_clip, const String &p_name, double p_source_time, double p_tolerance);
// Writes the key at p_source_time when the property is animated, else the stored value.
void set_param(const Dictionary &p_clip, const String &p_name, double p_value, double p_source_time, double p_tolerance);
void toggle_key(const Dictionary &p_clip, const String &p_name, double p_source_time, double p_tolerance);
void reset_param(const Dictionary &p_clip, const String &p_name); // Removes its keys too.
// Fills every property a clip of its kind has, clamped.
void fill_clip_defaults(const Dictionary &p_clip);

Dictionary get_default(); // One video track, one audio track, no clips.
// Every key present and valid; unknown keys are kept, markers sorted, IDs unique, overlaps trimmed. A schema 1
// file (clips in a row and one music file) is moved onto tracks.
Dictionary normalize(const Dictionary &p_data);
// The file, or the default when there is none. An unreadable file gives the default and sets r_error.
Dictionary read(String &r_error);
String write(const Dictionary &p_data); // An error message, or "". Backs a schema 1 file up first.

// The imported resource, or for a file the editor hasn't imported, the file read directly.
Ref<AudioStream> load_audio(const String &p_path);
// Seconds of an audio or video file; 0 when it can't be told (a video needs FFmpeg).
double media_length(const String &p_path);
String kind_of_file(const String &p_path); // "audio", "video", "image" or "".

double clip_length(const Dictionary &p_clip);
double clip_end(const Dictionary &p_clip);
double total_length(const Dictionary &p_data); // The last clip's end, on any track.
double picture_length(const Dictionary &p_data); // The last video-track clip's end: what a render covers.
struct Layer {
	int clip = -1; // Index into "clips".
	double source_time = 0.0;
};
Vector<Layer> layers_at(const Dictionary &p_data, double p_time); // The visible picture clips, bottom first.
bool is_locked(const Dictionary &p_data, const String &p_track_id);
PackedStringArray linked_clips(const Dictionary &p_data, const String &p_id); // p_id and its link partners.
String make_link_id(const Dictionary &p_data);
// Splits every clip of p_ids that p_time falls inside; the right halves of a link group are linked to each other.
// Returns how many were split.
int split_clips(Dictionary &r_data, const PackedStringArray &p_ids, double p_time);
int find_clip(const Dictionary &p_data, const String &p_id); // -1 when none.
int find_track(const Dictionary &p_data, const String &p_id);
String first_track(const Dictionary &p_data, const String &p_type);
String track_type_for(const String &p_kind); // The track type a clip kind belongs on.
// Not muted, and soloed if any track of its type is.
bool is_audible(const Dictionary &p_data, const String &p_track_id);
// The clip that is the picture at p_time and the time inside its shot or file; -1 in a gap. The very end holds
// the last frame.
int video_clip_at(const Dictionary &p_data, double p_time, double &r_source_time);
bool is_free(const Dictionary &p_data, const String &p_track_id, double p_start, double p_end);
String make_clip_id(const Dictionary &p_data); // clip_<n>, unused.
String add_track(Dictionary &r_data, const String &p_type); // Returns the new track's ID.
// NLE overwrite: trims, splits or removes what the clip p_id covers on its own track.
void overwrite(Dictionary &r_data, const String &p_id);
// Splits clip p_index at p_time (the file is untouched). Returns the second clip's index, or -1 with r_error
// when p_time isn't at least MIN_CLIP inside it.
int split_clip(Dictionary &r_data, int p_index, double p_time, String &r_error);
// The longest out point of the clips of this shot, or 0 when none uses it.
double shot_out(const Dictionary &p_data, const String &p_shot_path);
// The beat marker nearest p_time, when it is within p_range seconds; else p_time.
double snap_to_marker(const Dictionary &p_data, double p_time, double p_range);
// A beat every 60 / p_bpm seconds from p_first up to p_end.
Array make_beat_grid(double p_bpm, double p_first, double p_end);
String self_test(); // Migration, overwrite and solo checks; "" when all pass.
} // namespace StudioKimyaSequence

// Plays the audible audio clips of a timeline in step with a clock: the Timeline preview and the Nodes viewer.
class StudioKimyaMixer : public Node {
	GDCLASS(StudioKimyaMixer, Node);

	struct Voice {
		AudioStreamPlayer *player = nullptr;
		double origin = 0.0; // Timeline time of the file's start.
		String bus; // A runtime bus holding the pan effect; "" while the clip is centered.
		Ref<AudioEffectPanner> panner;
	};
	void _apply_mix(Voice &r_voice, double p_volume_db, double p_pan);
	void _remove_buses();

protected:
	void _notification(int p_what);

	HashMap<String, Ref<AudioStream>> streams;
	HashMap<String, Voice> voices; // By clip ID.
	double last_time = -1.0;

public:
	void sync(const Dictionary &p_data, double p_time); // Call every frame while playing.
	// The timeline time the music is at, from the first playing voice.
	bool heard_time(double &r_time) const;
	void stop();
	void forget(); // Stops and drops the loaded files, so changed ones are read again.
};
