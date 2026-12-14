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

#include "core/string/ustring.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"

// The multi-shot timeline, res://data/kimya_timeline.json (see KIMYA_SPEC.md, "Timeline page"):
// {schema_version, audio_path, audio_offset_sec, bpm, snap_to_beats, beat_markers: [seconds],
//  clips: [{id, shot_path, in_sec, out_sec}]}. Clips play one after another in array order; in_sec and
// out_sec are times inside the shot. The audio file starts at audio_offset_sec on the timeline.
// (Not to be confused with StudioKimyaTimeline, the Nodes page's keyframe strip.)
namespace StudioKimyaSequence {
inline constexpr const char *PATH = "res://data/kimya_timeline.json";
static constexpr double MIN_CLIP = 0.05; // Seconds.

Dictionary get_default();
// Every key present and valid; unknown keys are kept, markers sorted, clip IDs unique.
Dictionary normalize(const Dictionary &p_data);
// The file, or the default when there is none. An unreadable file gives the default and sets r_error.
Dictionary read(String &r_error);
String write(const Dictionary &p_data); // An error message, or "".

double clip_length(const Dictionary &p_clip);
double clip_start(const Dictionary &p_data, int p_index); // Where the clip begins on the timeline.
double total_length(const Dictionary &p_data); // Of the clips.
// The clip showing at p_time and the time inside its shot; -1 when there are no clips. Past the end the
// last clip holds its out point.
int resolve(const Dictionary &p_data, double p_time, double &r_shot_time);
String make_clip_id(const Dictionary &p_data); // clip_<n>, unused.
// Splits the clip at p_time into two that play on one after the other (the shot file is untouched). Returns
// the second clip's index, or -1 with r_error when p_time is outside the clips or within MIN_CLIP of a cut.
int split_clip(Dictionary &r_data, double p_time, String &r_error);
// The beat marker nearest p_time, when it is within p_range seconds; else p_time.
double snap_to_marker(const Dictionary &p_data, double p_time, double p_range);
// A beat every 60 / p_bpm seconds from p_first up to p_end.
Array make_beat_grid(double p_bpm, double p_first, double p_end);
} // namespace StudioKimyaSequence
