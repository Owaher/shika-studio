/**************************************************************************/
/*  studio_kimya_graph.h                                                  */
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

#include "core/math/transform_3d.h"
#include "core/math/vector2i.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/vector.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"
#include "scene/resources/environment.h"

class Camera3D;
class Node3D;

// Kimya shot graphs (see KIMYA_SPEC.md, "Shots and graph"): one graph per shot in res://shots/<shot_id>.json.
// Values stay in their JSON form: a number, a bool, a string, or an array of numbers ([x, y, z] for vectors,
// [r, g, b, a] for colours). Keyframes are in seconds. Every value is a pure function of the time: nothing
// adds up deltas, so any frame can be evaluated on its own.
namespace StudioKimyaGraph {

inline constexpr const char *SHOTS_DIR = "res://shots";
inline constexpr int SCHEMA_VERSION = 1;
inline constexpr int MAX_MERGE_INPUTS = 4;

// Vocabulary.
PackedStringArray get_node_types(); // asset, character, puppet, text3d, transform, merge, light, camera, overlays, video_plane, image_plane, image_overlay, render.
String get_type_label(const String &p_type); // Translated.
int get_input_count(const String &p_type); // 0, 1, or MAX_MERGE_INPUTS (merge).
bool has_output(const String &p_type); // Every type but render.
bool is_overlay_type(const String &p_type); // dialogue_box, balloon, subtitle, image_overlay: on-screen, no 3D transform.
PackedStringArray get_modifier_types(); // shake, follow, look_at, path, expression, follower (Text3D glyphs).
PackedStringArray get_interpolations(); // linear, smooth, stepped.
// The fixed choices of a parameter or modifier field (light_type, billboard, asset_kind, ease, ...); empty when free.
PackedStringArray get_param_choices(const String &p_key);
// The pixel size of a texture file (res:// or absolute; imported or not). (0, 0) when it can't be read.
Size2i get_image_size(const String &p_path);
// Keyable: a number or vector / colour parameter that isn't structural (structural ones rebuild the scene).
bool is_animatable_param(const String &p_param, const Variant &p_value);

// Data.
Dictionary default_shot(const String &p_id, const String &p_title); // Camera and Sun -> Merge -> Render.
Dictionary default_node(const String &p_type, const String &p_id);
Dictionary default_modifier(const String &p_type, const String &p_param);
Dictionary default_camera_move(double p_start);
// Every key present and in range; unknown keys are kept, bad connections dropped, keys sorted by time.
Dictionary normalize(const Dictionary &p_shot);
String path_for_id(const String &p_id);
PackedStringArray list_shots(); // Every res://shots/*.json, sorted.
Dictionary read_shot(const String &p_path, String &r_error); // Normalized; empty with r_error when unreadable.
String write_shot(const String &p_path, const Dictionary &p_shot); // An error message, or "".
String make_node_id(const Dictionary &p_shot, const String &p_type); // <type>_<n>, unused.
// The node with this ID (shared with p_shot, so editing it edits the shot), or an empty Dictionary.
Dictionary find_node(const Dictionary &p_shot, const String &p_id);

// Connections: [{from, to, to_port}], at most one per input port.
String input_of(const Dictionary &p_shot, const String &p_node_id, int p_port);
// Whether p_from's output feeding p_to would close a loop.
bool would_cycle(const Dictionary &p_shot, const String &p_from, const String &p_to);
// Replaces whatever fed that port. False (nothing changed) for a loop, a bad port or a missing node.
bool connect_nodes(Dictionary &r_shot, const String &p_from, const String &p_to, int p_port);
void disconnect_input(Dictionary &r_shot, const String &p_to, int p_port);
void remove_node(Dictionary &r_shot, const String &p_id); // With its connections.

// Keyframes: node.keyframes[param] = [{t, v, interp}] sorted by t; interp is the segment leaving that key.
// A key may also hold Bezier handles for "smooth" segments, as offsets [dt, dv] from the key: in_handle and
// out_handle (one pair for a number; an array with a pair or null per component for a vector) and broken (the two
// sides no longer move together). A side without a handle keeps the Catmull-Rom tangent.
static constexpr double KEY_TIME_EPSILON = 0.0005; // Keys closer than half a millisecond are the same key.
int find_key(const Dictionary &p_node, const String &p_param, double p_time); // -1 when none.
bool has_keys(const Dictionary &p_node, const String &p_param);
// Adds a key or replaces the one at p_time. p_interp "" keeps the replaced key's (new keys: smooth).
void set_key(Dictionary &r_node, const String &p_param, double p_time, const Variant &p_value, const String &p_interp = String());
bool remove_key(Dictionary &r_node, const String &p_param, double p_time);
void sort_keys(Array &r_keys);

// A Character node's "animation" is the one keyed parameter that holds a string: its keys are always "stepped" and
// may hold restart_frame (default true: the frames start over at that key).
inline constexpr const char *ANIMATION_PARAM = "animation";
// The animation at p_time: the last key at or before it, else params.animation. r_elapsed gets the seconds since
// the last key that restarted the frames (since the shot's start when none did).
String animation_at(const Dictionary &p_node, double p_time, double p_fps, double &r_elapsed);

// Evaluation.
// Animate on Ns: floor(t * fps / N) * N / fps when N > 1, else t.
double quantize_time(double p_time, double p_fps, int p_animate_on_n);
// The curve's value at p_time (held before the first and after the last key); Variant() with no keys.
Variant sample_curve(const Array &p_keys, double p_time);
// The handle of p_component on one side of a key: the stored one, else the one that draws the segment as it is.
// False when there is no segment on that side.
bool get_handle(const Array &p_keys, int p_index, int p_component, bool p_out, double &r_dt, double &r_dv);
// Stores it (clamped so time never runs backwards) and makes that segment "smooth". With p_break false, and a key
// that isn't broken, the other side turns to the same slope.
void set_handle(Array &r_keys, int p_index, int p_component, bool p_out, double p_dt, double p_dv, bool p_break);
void align_handles(Array &r_keys, int p_index); // Clears broken: the in side follows the out side.
// The parameter at p_time: its curve (or static value) at the node's quantized time, then its modifiers in order.
Variant evaluate(const Dictionary &p_shot, const Dictionary &p_node, const String &p_param, double p_time, double p_fps);
// Deterministic value noise in -1..1, smooth in p_x, one independent stream per seed and component.
double noise(int p_seed, double p_x, int p_component = 0);
// A safe math expression: numbers, + - * / % ^, parentheses, the variables in p_vars and pi / tau, and
// sin cos tan asin acos atan abs floor ceil round sqrt exp log sign frac, atan2 pow min max fmod step,
// clamp lerp smoothstep, noise(x[, seed]). False with r_error on a syntax error or a non-finite result.
bool evaluate_expression(const String &p_expression, const HashMap<String, double> &p_vars, double &r_value, String &r_error);

// Building: nodes build real Godot nodes through the shared Studio builders.
struct Build {
	Node3D *root = nullptr; // The Render node's tree; the caller owns it. nullptr without a Render node.
	HashMap<String, Vector<Node3D *>> nodes; // Graph node ID -> its holder(s); a node feeding two inputs has two.
	Camera3D *camera = nullptr; // The active render camera: the first Camera node upstream of Render.
	String camera_node;
	Ref<Environment> environment; // From a Light's lighting preset, else a Scene asset's own; may be null.
	PackedStringArray problems;
};
Build build(const Dictionary &p_shot);
// A Camera node's pose at p_time in its parent's space: its parameters, then its Camera Director moves. Works for a
// camera that isn't built (not wired to Render), for the viewer and its frustum drawing.
void camera_pose(const Dictionary &p_shot, const Dictionary &p_node, double p_time, double p_fps, Transform3D &r_transform, real_t &r_fov);
// Sets every built node's animated values for p_time.
void apply(const Dictionary &p_shot, const Build &p_build, double p_time, double p_fps);

// Checks the evaluator (curves, Animate on Ns, noise, expressions, cycles). "" when all pass.
String self_test();

} // namespace StudioKimyaGraph
