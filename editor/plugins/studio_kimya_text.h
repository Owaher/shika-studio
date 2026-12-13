/**************************************************************************/
/*  studio_kimya_text.h                                                   */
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
#include "core/templates/hash_map.h"
#include "core/templates/vector.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"
#include "scene/resources/font.h"

class Node;
class Node3D;

// Kimya text (see KIMYA_SPEC.md, "Text and on-screen text"): the Text3D node (one mesh per glyph, so letters
// animate on their own, with the Follower modifier, a typewriter and text on a path), lyric / subtitle cue
// import, and the DialogueBox, Balloon and Subtitle overlays. Overlays are Controls in a CanvasLayer inside
// the viewer's SubViewport, so the live preview and a Movie Maker render draw them the same way (burned in).
namespace StudioKimyaText {

// Overlay sizes (font sizes, margins, box heights) are pixels of a 1080-line frame, scaled to the viewport.
inline constexpr double DESIGN_HEIGHT = 1080.0;
inline constexpr const char *FONTS_DIR = "res://fonts";

PackedStringArray list_fonts(); // Every font file in res://fonts (not nested), sorted.
Ref<Font> load_font(const String &p_path); // The editor's fallback font when p_path is empty or can't be loaded.

// Lyrics and subtitles: cues are [{start, end, text}] in seconds, sorted by start.
Array parse_srt(const String &p_text);
// [mm:ss.xx] lines (several tags per line allowed; [ar:] style tags skipped). A cue ends at the next tag; an
// empty line ends the one before it; the last lasts p_last_duration seconds.
Array parse_lrc(const String &p_text, double p_last_duration = 4.0);
Array read_lyrics(const String &p_path, String &r_error); // .srt or .lrc, by extension.
Dictionary cue_at(const Array &p_cues, double p_time); // The cue showing at p_time, or an empty Dictionary.
// Replaces the node's "typewriter" keys: 0 at each cue's start, rising (linear) to 1 over min(1 s, half the
// cue) and held there until the next cue.
void add_typewriter_keys(Dictionary &r_node, const Array &p_cues);

// Follower: each glyph's rank (it is delayed by rank * delay_sec) for left_to_right, right_to_left,
// center_out or random (repeatable for one seed).
Vector<double> follower_ranks(int p_count, const String &p_order, int p_seed);

// Text3D: (re)builds the glyphs under p_holder's "Glyphs" when the text or layout changes, then places,
// shows and colours them for p_time.
void apply_text3d(Node3D *p_holder, const Dictionary &p_shot, const Dictionary &p_node, double p_time, double p_fps);

// Overlays ("dialogue_box", "balloon", "subtitle"): a CanvasLayer named "Overlay".
Node *build_overlay(const String &p_type);
void apply_overlay(Node3D *p_holder, const Dictionary &p_shot, const Dictionary &p_node, const HashMap<String, Vector<Node3D *>> &p_nodes, double p_time, double p_fps);

String self_test(); // Lyric parsing, cues and follower ranks; "" when all pass.

} // namespace StudioKimyaText
