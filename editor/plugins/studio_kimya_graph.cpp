/**************************************************************************/
/*  studio_kimya_graph.cpp                                                */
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

#include "studio_kimya_graph.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/io/resource_loader.h"
#include "core/io/json.h"
#include "core/math/basis.h"
#include "core/math/math_funcs.h"
#include "core/templates/hash_set.h"
#include "editor/plugins/studio_camera_director.h"
#include "editor/plugins/studio_god_rays.h"
#include "editor/plugins/studio_kimya_puppet.h"
#include "editor/plugins/studio_kimya_text.h"
#include "editor/plugins/studio_kimya_video.h"
#include "editor/plugins/studio_lighting_presets.h"
#include "editor/plugins/studio_prop_builder.h"
#include "editor/plugins/studio_scene3d_builder.h"
#include "editor/plugins/studio_tiles_3d.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/light_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/node_3d.h"
#include "scene/3d/sprite_3d.h"
#include "scene/gui/control.h"
#include "scene/gui/texture_rect.h"
#include "scene/main/canvas_layer.h"
#include "scene/main/viewport.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "scene/resources/material.h"
#include "scene/resources/image_texture.h"

static constexpr const char *NODE_TYPES[] = { "asset", "character", "puppet", "text3d", "transform", "merge", "light", "camera", "dialogue_box", "balloon", "subtitle", "video_plane", "image_plane", "image_overlay", "render" };
static constexpr const char *NODE_LABELS[] = { TTRC("Asset"), TTRC("Character"), TTRC("Puppet"), TTRC("Text3D"), TTRC("Transform"), TTRC("Merge"), TTRC("Light"), TTRC("Camera"), TTRC("Dialogue Box"), TTRC("Balloon"), TTRC("Subtitle"), TTRC("Video Plane"), TTRC("Image Plane"), TTRC("Image Overlay"), TTRC("Render") };
static constexpr const char *MODIFIER_TYPES[] = { "shake", "follow", "look_at", "path", "expression", "follower" };
static constexpr const char *INTERPOLATIONS[] = { "linear", "smooth", "stepped" };
// Numbers that pick what is built, so they rebuild the scene instead of being keyed.
static constexpr const char *STRUCTURAL_NUMBERS[] = { "tile_column", "tile_row", "pixel_size" };
static constexpr int MAX_ANIMATE_ON_N = 12;
static constexpr int MAX_EVAL_DEPTH = 8; // Follow / Look-at chains.

// ---------------------------------------------------------------------------------------------
// Values in JSON form.

static bool _is_number(const Variant &p_value) {
	return p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT;
}

// A number or an array of numbers as components; false for anything else.
static bool _comps(const Variant &p_value, Vector<double> &r_comps) {
	r_comps.clear();
	if (_is_number(p_value)) {
		r_comps.push_back(double(p_value));
		return true;
	}
	if (p_value.get_type() != Variant::ARRAY) {
		return false;
	}
	const Array array = p_value;
	for (int i = 0; i < array.size(); i++) {
		if (!_is_number(array[i])) {
			r_comps.clear();
			return false;
		}
		r_comps.push_back(double(array[i]));
	}
	return !r_comps.is_empty();
}

static Variant _from_comps(const Vector<double> &p_comps, const Variant &p_like) {
	if (_is_number(p_like) && p_comps.size() == 1) {
		return p_comps[0];
	}
	Array array;
	for (const double c : p_comps) {
		array.push_back(c);
	}
	return array;
}

static Array _vec(double p_x, double p_y, double p_z) {
	Array array;
	array.push_back(p_x);
	array.push_back(p_y);
	array.push_back(p_z);
	return array;
}

static Array _pair(double p_x, double p_y) {
	Array array;
	array.push_back(p_x);
	array.push_back(p_y);
	return array;
}

static Vector3 _to_vec3(const Variant &p_value, const Vector3 &p_default) {
	Vector<double> c;
	return (_comps(p_value, c) && c.size() >= 3) ? Vector3(c[0], c[1], c[2]) : p_default;
}

// Colours are [r, g, b(, a)] arrays; lighting presets store "#rrggbb" strings.
static Color _to_color(const Variant &p_value, const Color &p_default) {
	if (p_value.get_type() == Variant::STRING) {
		return Color::html_is_valid(p_value) ? Color::html(p_value) : p_default;
	}
	Vector<double> c;
	return (_comps(p_value, c) && c.size() >= 3) ? Color(c[0], c[1], c[2], c.size() > 3 ? c[3] : 1.0) : p_default;
}

static Basis _degrees_basis(const Vector3 &p_degrees) {
	return Basis::from_euler(Vector3(Math::deg_to_rad(p_degrees.x), Math::deg_to_rad(p_degrees.y), Math::deg_to_rad(p_degrees.z)));
}

// ---------------------------------------------------------------------------------------------
// Vocabulary.

PackedStringArray StudioKimyaGraph::get_node_types() {
	PackedStringArray types;
	for (const char *type : NODE_TYPES) {
		types.push_back(type);
	}
	return types;
}

String StudioKimyaGraph::get_type_label(const String &p_type) {
	for (int i = 0; i < int(std_size(NODE_TYPES)); i++) {
		if (p_type == NODE_TYPES[i]) {
			return TTRGET(NODE_LABELS[i]);
		}
	}
	return p_type.capitalize();
}

int StudioKimyaGraph::get_input_count(const String &p_type) {
	if (p_type == "merge") {
		return MAX_MERGE_INPUTS;
	}
	return (p_type == "transform" || p_type == "render") ? 1 : 0;
}

bool StudioKimyaGraph::is_overlay_type(const String &p_type) {
	return p_type == "dialogue_box" || p_type == "balloon" || p_type == "subtitle" || p_type == "image_overlay";
}

bool StudioKimyaGraph::has_output(const String &p_type) {
	return p_type != "render";
}

PackedStringArray StudioKimyaGraph::get_modifier_types() {
	PackedStringArray types;
	for (const char *type : MODIFIER_TYPES) {
		types.push_back(type);
	}
	return types;
}

PackedStringArray StudioKimyaGraph::get_interpolations() {
	PackedStringArray list;
	for (const char *interp : INTERPOLATIONS) {
		list.push_back(interp);
	}
	return list;
}

PackedStringArray StudioKimyaGraph::get_param_choices(const String &p_key) {
	if (p_key == "light_type") {
		return PackedStringArray({ "directional", "omni", "spot" });
	} else if (p_key == "asset_kind") {
		return PackedStringArray({ "prop", "scene", "tile" });
	} else if (p_key == "tile_orientation") {
		return PackedStringArray({ "floor", "wall" });
	} else if (p_key == "billboard") {
		return PackedStringArray({ "fixed_y", "enabled", "disabled" });
	} else if (p_key == "facing") {
		return PackedStringArray({ "right", "left", "down", "up" });
	} else if (p_key == "ease") {
		return PackedStringArray({ "linear", "in", "out", "in_out" });
	} else if (p_key == "interp") {
		return get_interpolations();
	} else if (p_key == "text_style") {
		return PackedStringArray({ "extruded", "flat" });
	} else if (p_key == "alignment") {
		return PackedStringArray({ "left", "center", "right" });
	} else if (p_key == "order") {
		return PackedStringArray({ "left_to_right", "right_to_left", "center_out", "random" });
	} else if (p_key == "balloon_mode") {
		return PackedStringArray({ "screen", "target" });
	} else if (p_key == "box_position") {
		return PackedStringArray({ "bottom", "top" });
	} else if (p_key == "billboard_mode") {
		return PackedStringArray({ "disabled", "fixed_y", "enabled" });
	} else if (p_key == "alpha_cut") {
		return PackedStringArray({ "blend", "discard" });
	} else if (p_key == "fit_mode") {
		return PackedStringArray({ "contain", "cover", "stretch", "pixel_size" });
	}
	return PackedStringArray();
}

bool StudioKimyaGraph::is_animatable_param(const String &p_param, const Variant &p_value) {
	for (const char *key : STRUCTURAL_NUMBERS) {
		if (p_param == key) {
			return false;
		}
	}
	Vector<double> c;
	return _comps(p_value, c);
}

// ---------------------------------------------------------------------------------------------
// Data.

Dictionary StudioKimyaGraph::default_node(const String &p_type, const String &p_id) {
	Dictionary node;
	node["id"] = p_id;
	node["type"] = p_type;
	node["name"] = p_type.capitalize();
	node["position"] = _pair(0, 0); // On the graph canvas, in pixels.
	node["animate_on_n"] = 1;
	Dictionary params;
	if (p_type == "asset") {
		params["asset_kind"] = "prop";
		params["source"] = ""; // A res://props/*.json or *.glb, or a res://scenes/*.json (3D).
		params["tileset_id"] = ""; // asset_kind "tile": a res://data/tilesets.json tileset and its cell.
		params["tile_column"] = 0;
		params["tile_row"] = 0;
		params["tile_orientation"] = "floor";
	} else if (p_type == "character") {
		params["character_id"] = ""; // res://data/characters.json.
		params["animation"] = "idle";
		params["frame"] = -1; // -1 plays the animation by time; 0+ shows that cell of it (keyable, held).
		params["facing"] = "right";
		params["moving"] = false; // Plays walk instead of idle.
		params["rpg"] = false; // Use the RPG (top-down) sheet when the character has one.
		params["billboard"] = "fixed_y";
		params["pixel_size"] = 0.01; // Metres per pixel (100 px = 1 m).
	} else if (p_type == "light") {
		params["light_type"] = "directional";
		params["preset"] = ""; // A lighting preset: picking one copies its sun here; its environment is used.
		Array white = _vec(1, 1, 1);
		white.push_back(1.0);
		params["color"] = white;
		params["energy"] = 1.0;
		params["range"] = 10.0;
		params["spot_angle"] = 45.0;
		params["shadow"] = true;
		params["god_ray"] = false; // Omni and Spot: volumetric rays (StudioGodRays), which turn shadows on.
		params["ray_opacity"] = 0.25;
	} else if (p_type == "camera") {
		params["fov"] = 40.0;
		params["moves"] = Array(); // Camera director moves: [{start, duration, ease, position, rotation_deg, fov}].
	} else if (p_type == "puppet") {
		params["puppet_id"] = ""; // res://puppets/<id>/puppet.json; its parts add part.<name>.<channel> parameters.
	} else if (p_type == "text3d") {
		params["text"] = "Text";
		params["font"] = ""; // A res://fonts file; "" is the editor's default font.
		params["font_size"] = 64.0; // Font pixels.
		params["pixel_size"] = 0.01; // Metres per font pixel.
		params["text_style"] = "extruded";
		params["depth"] = 0.05; // Metres (extruded only).
		params["alignment"] = "center";
		params["line_spacing"] = 1.0;
		Array white = _vec(1, 1, 1);
		white.push_back(1.0);
		params["color"] = white;
		params["emission_color"] = white.duplicate();
		params["emission"] = 0.0;
		params["typewriter"] = 1.0; // 0..1 of the glyphs shown.
		params["glyph_offset"] = _vec(0, 0, 0); // Per glyph, delayed by a Follower modifier.
		params["glyph_rotation_deg"] = _vec(0, 0, 0);
		params["glyph_scale"] = _vec(1, 1, 1);
		params["glyph_opacity"] = 1.0;
		params["path_enabled"] = false;
		Array path;
		path.push_back(_vec(-2, 0, 0));
		path.push_back(_vec(0, 1, 0));
		path.push_back(_vec(2, 0, 0));
		params["path_points"] = path;
		params["path_offset"] = 0.0; // Metres along the path.
		params["cues"] = Array(); // Lyric cues [{start, end, text}]: when present they replace text.
	} else if (p_type == "dialogue_box") {
		params["style"] = "DEFAULT"; // res://data/dialogue_boxes.json.
		params["speaker"] = "";
		params["text"] = "";
		params["portrait"] = ""; // A texture path.
		params["font"] = "";
		params["font_size"] = 36.0; // Pixels of a 1080-line frame (as every overlay size).
		Array white = _vec(1, 1, 1);
		white.push_back(1.0);
		params["color"] = white;
		params["box_position"] = "bottom";
		params["box_height"] = 260.0;
		params["margin"] = 40.0;
		params["typewriter"] = 1.0;
		params["opacity"] = 1.0;
	} else if (p_type == "balloon") {
		params["balloon_id"] = ""; // The Database's balloons registry.
		params["balloon_mode"] = "screen"; // screen: at screen_position; target: above the target node.
		params["target"] = "";
		params["screen_position"] = _pair(0.5, 0.4); // 0..1 of the frame.
		params["start"] = 0.0; // Seconds; shown for the balloon's own duration.
		params["opacity"] = 1.0;
	} else if (p_type == "subtitle") {
		params["text"] = "";
		params["cues"] = Array();
		params["font"] = "";
		params["font_size"] = 42.0;
		Array white = _vec(1, 1, 1);
		white.push_back(1.0);
		params["color"] = white;
		Array black = _vec(0, 0, 0);
		black.push_back(1.0);
		params["outline_color"] = black;
		params["outline_size"] = 6;
		params["shadow"] = true;
		params["bottom_margin"] = 60.0;
		params["opacity"] = 1.0;
	} else if (p_type == "video_plane") {
		params["video_path"] = ""; // .ogv, or .mp4 / .mov / .webm (converted into res://renders/video_cache).
		params["start_time_sec"] = 0.0; // The shot time the clip appears at.
		params["in_offset_sec"] = 0.0; // The video time shown at that moment.
		params["speed"] = 1.0;
		params["loop"] = false; // From in_offset_sec to the end, again and again; off holds the last frame.
		params["width_m"] = 4.0; // The height follows the video's aspect.
		params["opacity"] = 1.0;
		params["billboard"] = "disabled";
		params["shaded"] = true; // Lit by the scene and casting shadows; older shots keep their saved false.
		params["chroma_key"] = false;
		Array green = _vec(0, 1, 0);
		green.push_back(1.0);
		params["chroma_color"] = green;
		params["chroma_threshold"] = 0.4;
	} else if (p_type == "image_plane") {
		params["texture_path"] = ""; // A res:// image (png, jpg, webp).
		params["width_m"] = 4.0; // Match Image Resolution sets both from the image's pixels (1000 px = 1 m).
		params["height_m"] = 2.25;
		params["pivot"] = "center"; // center, bottom_center (the plane stands on its origin).
		params["billboard_mode"] = "disabled";
		params["double_sided"] = true;
		params["shaded"] = true; // Affected by Lights & Shadows.
		params["alpha_cut"] = "blend"; // discard: alpha scissor, so cut-outs cast shadows.
		params["filter_nearest"] = false;
		params["flip_h"] = false;
		params["flip_v"] = false;
		params["opacity"] = 1.0;
		Array white = _vec(1, 1, 1);
		white.push_back(1.0);
		params["tint"] = white;
		params["emission_color"] = white.duplicate();
		params["emission_energy"] = 0.0; // 0..8.
	} else if (p_type == "image_overlay") {
		params["texture_path"] = "";
		params["fit_mode"] = "contain"; // contain, cover, stretch, pixel_size (1 image px = 1 px of a 1080-line frame).
		params["offset_px"] = _pair(0, 0); // From the frame's centre, in pixels of a 1080-line frame.
		params["scale"] = _pair(1, 1);
		params["rotation_deg"] = 0.0;
		params["filter_nearest"] = false;
		params["z_order"] = 0; // CanvasLayer order; text overlays sit on layers 1 to 3.
		params["opacity"] = 1.0;
		Array white = _vec(1, 1, 1);
		white.push_back(1.0);
		params["tint"] = white;
	}
	if (p_type != "merge" && p_type != "render" && !is_overlay_type(p_type)) {
		const bool is_light = p_type == "light";
		const bool is_camera = p_type == "camera";
		params["position"] = is_light ? _vec(0, 4, 0) : (is_camera ? _vec(0, 1.5, 6) : ((p_type == "video_plane" || p_type == "image_plane") ? _vec(0, 1.5, 0) : _vec(0, 0, 0)));
		// A new camera looks at the origin: pitched down by atan(1.5 / 6).
		params["rotation_deg"] = is_light ? _vec(-50, -30, 0) : (is_camera ? _vec(-14.036243, 0, 0) : _vec(0, 0, 0));
		if (!is_light && !is_camera) {
			params["scale"] = _vec(1, 1, 1);
		}
		if (p_type == "transform") {
			params["pivot"] = _vec(0, 0, 0); // Rotation and scale happen about this point; position is where it ends up.
		}
	}
	node["params"] = params;
	node["keyframes"] = Dictionary();
	node["modifiers"] = Array();
	return node;
}

Dictionary StudioKimyaGraph::default_modifier(const String &p_type, const String &p_param) {
	Dictionary modifier;
	modifier["type"] = p_type;
	modifier["param"] = p_param;
	modifier["enabled"] = true;
	if (p_type == "shake") {
		modifier["amplitude"] = 0.05;
		modifier["frequency"] = 8.0; // Noise cells per second.
		modifier["seed"] = 1;
	} else if (p_type == "follow") {
		modifier["target"] = "";
		modifier["offset"] = _vec(0, 0, 0);
	} else if (p_type == "look_at") {
		modifier["target"] = "";
	} else if (p_type == "path") {
		Array points;
		points.push_back(_vec(0, 0, 0));
		points.push_back(_vec(2, 0, 0));
		modifier["points"] = points;
		modifier["start"] = 0.0;
		modifier["duration"] = 2.0;
		modifier["smooth"] = true;
		modifier["loop"] = false;
		modifier["relative"] = false; // Adds the path to the value instead of replacing it.
	} else if (p_type == "follower") {
		// Text3D: each glyph's glyph_* channels run delay_sec * its rank late (param is ignored).
		modifier["delay_sec"] = 0.05;
		modifier["order"] = "left_to_right";
		modifier["seed"] = 1;
	} else if (p_type == "expression") {
		modifier["expression"] = "value";
		modifier["component"] = -1; // -1: every component; 0, 1, 2: x, y, z only.
	}
	return modifier;
}

Dictionary StudioKimyaGraph::default_camera_move(double p_start) {
	Dictionary move;
	move["start"] = p_start;
	move["duration"] = 1.0;
	move["ease"] = "in_out";
	move["position"] = _vec(0, 1.6, 6);
	move["rotation_deg"] = _vec(0, 0, 0);
	move["fov"] = 40.0;
	return move;
}

Dictionary StudioKimyaGraph::default_shot(const String &p_id, const String &p_title) {
	Dictionary shot;
	shot["schema_version"] = SCHEMA_VERSION;
	shot["id"] = p_id;
	shot["title"] = p_title;
	shot["duration"] = 5.0;
	Array nodes;
	const char *types[] = { "camera", "light", "merge", "render" };
	const Vector2 positions[] = { Vector2(40, 40), Vector2(40, 240), Vector2(320, 120), Vector2(560, 120) };
	for (int i = 0; i < 4; i++) {
		Dictionary node = default_node(types[i], String(types[i]) + "_1");
		node["position"] = _pair(positions[i].x, positions[i].y);
		if (String(types[i]) == "light") {
			node["name"] = "Sun";
		}
		nodes.push_back(node);
	}
	shot["nodes"] = nodes;
	shot["connections"] = Array();
	connect_nodes(shot, "camera_1", "merge_1", 0);
	connect_nodes(shot, "light_1", "merge_1", 1);
	connect_nodes(shot, "merge_1", "render_1", 0);
	return shot;
}

static bool _valid_type(const String &p_type) {
	for (const char *type : NODE_TYPES) {
		if (p_type == type) {
			return true;
		}
	}
	return false;
}

static String _free_id(const HashSet<String> &p_used, const String &p_type) {
	for (int n = 1;; n++) {
		const String id = p_type + "_" + itos(n);
		if (!p_used.has(id)) {
			return id;
		}
	}
}

static Array _clean_keys(const Variant &p_keys, const String &p_param) {
	Array keys;
	if (p_keys.get_type() != Variant::ARRAY) {
		return keys;
	}
	const Array source = p_keys;
	for (int i = 0; i < source.size(); i++) {
		if (source[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary key = source[i];
		Vector<double> c;
		const bool text = p_param == StudioKimyaGraph::ANIMATION_PARAM && key.get("v", Variant()).get_type() == Variant::STRING;
		if (!_is_number(key.get("t", Variant())) || (!text && !_comps(key.get("v", Variant()), c))) {
			continue;
		}
		Dictionary clean = key.duplicate();
		clean["t"] = MAX(0.0, double(key["t"]));
		if (text) {
			clean["interp"] = "stepped";
			clean["restart_frame"] = bool(key.get("restart_frame", true));
		} else if (!StudioKimyaGraph::get_interpolations().has(String(key.get("interp", "")))) {
			clean["interp"] = "smooth";
		}
		keys.push_back(clean);
	}
	StudioKimyaGraph::sort_keys(keys);
	return keys;
}

Dictionary StudioKimyaGraph::normalize(const Dictionary &p_shot) {
	Dictionary shot = p_shot.duplicate(true);
	shot["schema_version"] = SCHEMA_VERSION;
	if (shot.get("id", Variant()).get_type() != Variant::STRING) {
		shot["id"] = "";
	}
	if (shot.get("title", Variant()).get_type() != Variant::STRING) {
		shot["title"] = shot["id"];
	}
	shot["duration"] = _is_number(shot.get("duration", Variant())) ? CLAMP(double(shot["duration"]), 0.1, 3600.0) : 5.0;

	Array nodes;
	HashSet<String> ids;
	const Variant node_list = shot.get("nodes", Array());
	const Array source_nodes = node_list.get_type() == Variant::ARRAY ? Array(node_list) : Array();
	for (int i = 0; i < source_nodes.size(); i++) {
		if (source_nodes[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary source = source_nodes[i];
		const String type = source.get("type", String());
		if (!_valid_type(type)) {
			continue;
		}
		String id = source.get("id", String());
		if (id.is_empty() || ids.has(id)) {
			id = _free_id(ids, type);
		}
		ids.insert(id);
		Dictionary node = default_node(type, id);
		Dictionary params = node["params"];
		const Array source_keys = source.keys();
		for (int k = 0; k < source_keys.size(); k++) {
			const String key = source_keys[k];
			const Variant value = source[source_keys[k]];
			if (key == "params" && value.get_type() == Variant::DICTIONARY) {
				const Dictionary source_params = value;
				const Array param_keys = source_params.keys();
				for (int p = 0; p < param_keys.size(); p++) {
					params[param_keys[p]] = source_params[param_keys[p]]; // Unknown parameters are kept.
				}
			} else if (key != "id" && key != "type" && key != "params") {
				node[key] = value;
			}
		}
		Vector<double> c;
		if (!_comps(node["position"], c) || c.size() != 2) {
			node["position"] = _pair(0, 0);
		}
		node["animate_on_n"] = _is_number(node["animate_on_n"]) ? CLAMP(int(node["animate_on_n"]), 1, MAX_ANIMATE_ON_N) : 1;
		if (node["name"].get_type() != Variant::STRING) {
			node["name"] = type.capitalize();
		}
		Dictionary keyframes;
		if (node["keyframes"].get_type() == Variant::DICTIONARY) {
			const Dictionary source_keyframes = node["keyframes"];
			const Array params_keyed = source_keyframes.keys();
			for (int k = 0; k < params_keyed.size(); k++) {
				const Array keys = _clean_keys(source_keyframes[params_keyed[k]], params_keyed[k]);
				if (!keys.is_empty()) {
					keyframes[params_keyed[k]] = keys;
				}
			}
		}
		node["keyframes"] = keyframes;
		Array modifiers;
		if (node["modifiers"].get_type() == Variant::ARRAY) {
			const Array list = node["modifiers"];
			for (int m = 0; m < list.size(); m++) {
				if (list[m].get_type() != Variant::DICTIONARY) {
					continue;
				}
				const Dictionary modifier = list[m];
				const String modifier_type = modifier.get("type", String());
				if (!get_modifier_types().has(modifier_type)) {
					continue;
				}
				Dictionary clean = default_modifier(modifier_type, modifier.get("param", "position"));
				const Array modifier_keys = modifier.keys();
				for (int k = 0; k < modifier_keys.size(); k++) {
					clean[modifier_keys[k]] = modifier[modifier_keys[k]];
				}
				modifiers.push_back(clean);
			}
		}
		node["modifiers"] = modifiers;
		nodes.push_back(node);
	}
	shot["nodes"] = nodes;

	// Connections in file order; the first one into a port wins, and one that would loop is dropped.
	const Variant connection_list = shot.get("connections", Array());
	const Array source_connections = connection_list.get_type() == Variant::ARRAY ? Array(connection_list) : Array();
	shot["connections"] = Array();
	for (int i = 0; i < source_connections.size(); i++) {
		if (source_connections[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary connection = source_connections[i];
		const String to = connection.get("to", String());
		const int port = _is_number(connection.get("to_port", Variant())) ? int(connection["to_port"]) : 0;
		if (input_of(shot, to, port).is_empty()) {
			connect_nodes(shot, connection.get("from", String()), to, port);
		}
	}
	return shot;
}

String StudioKimyaGraph::path_for_id(const String &p_id) {
	return String(SHOTS_DIR).path_join(p_id + ".json");
}

PackedStringArray StudioKimyaGraph::list_shots() {
	PackedStringArray paths;
	if (!DirAccess::dir_exists_absolute(SHOTS_DIR)) {
		return paths;
	}
	PackedStringArray files = DirAccess::get_files_at(SHOTS_DIR);
	files.sort();
	for (const String &file : files) {
		if (file.get_extension().to_lower() == "json") {
			paths.push_back(String(SHOTS_DIR).path_join(file));
		}
	}
	return paths;
}

Dictionary StudioKimyaGraph::read_shot(const String &p_path, String &r_error) {
	r_error = String();
	Error err = OK;
	const String text = FileAccess::get_file_as_string(p_path, &err);
	if (err != OK) {
		r_error = vformat(TTR("%s can't be opened (error %d)."), p_path, err);
		return Dictionary();
	}
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(text) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		r_error = vformat(TTR("%s can't be read (line %d: %s)."), p_path, json->get_error_line(), json->get_error_message());
		return Dictionary();
	}
	Dictionary shot = normalize(json->get_data());
	if (String(shot["id"]).is_empty()) {
		shot["id"] = p_path.get_file().get_basename();
	}
	return shot;
}

String StudioKimyaGraph::write_shot(const String &p_path, const Dictionary &p_shot) {
	const Error dir_err = DirAccess::make_dir_recursive_absolute(SHOTS_DIR);
	if (dir_err != OK && dir_err != ERR_ALREADY_EXISTS) {
		return vformat(TTR("Couldn't create the folder %s (error %d)."), SHOTS_DIR, dir_err);
	}
	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE, &err);
	if (file.is_null()) {
		return vformat(TTR("Couldn't write %s (error %d)."), p_path, err != OK ? err : ERR_CANT_CREATE);
	}
	if (!file->store_string(JSON::stringify(p_shot, "\t", false) + "\n")) {
		return vformat(TTR("Couldn't write %s (error %d)."), p_path, ERR_FILE_CANT_WRITE);
	}
	return String();
}

String StudioKimyaGraph::make_node_id(const Dictionary &p_shot, const String &p_type) {
	HashSet<String> used;
	const Array nodes = p_shot.get("nodes", Array());
	for (int i = 0; i < nodes.size(); i++) {
		if (nodes[i].get_type() == Variant::DICTIONARY) {
			used.insert(String(Dictionary(nodes[i]).get("id", String())));
		}
	}
	return _free_id(used, p_type);
}

Dictionary StudioKimyaGraph::find_node(const Dictionary &p_shot, const String &p_id) {
	const Variant list = p_shot.get("nodes", Variant());
	if (p_id.is_empty() || list.get_type() != Variant::ARRAY) {
		return Dictionary();
	}
	const Array nodes = list;
	for (int i = 0; i < nodes.size(); i++) {
		if (nodes[i].get_type() == Variant::DICTIONARY && String(Dictionary(nodes[i]).get("id", String())) == p_id) {
			return nodes[i];
		}
	}
	return Dictionary();
}

// ---------------------------------------------------------------------------------------------
// Connections.

static Array _connections(const Dictionary &p_shot) {
	const Variant list = p_shot.get("connections", Variant());
	return list.get_type() == Variant::ARRAY ? Array(list) : Array();
}

String StudioKimyaGraph::input_of(const Dictionary &p_shot, const String &p_node_id, int p_port) {
	const Array connections = _connections(p_shot);
	for (int i = 0; i < connections.size(); i++) {
		const Dictionary connection = connections[i];
		if (String(connection.get("to", String())) == p_node_id && int(connection.get("to_port", 0)) == p_port) {
			return connection.get("from", String());
		}
	}
	return String();
}

bool StudioKimyaGraph::would_cycle(const Dictionary &p_shot, const String &p_from, const String &p_to) {
	// A loop when p_to is p_from or already feeds it (directly or further upstream).
	const Array connections = _connections(p_shot);
	Vector<String> stack;
	HashSet<String> seen;
	stack.push_back(p_from);
	while (!stack.is_empty()) {
		const String id = stack[stack.size() - 1];
		stack.remove_at(stack.size() - 1);
		if (id == p_to) {
			return true;
		}
		if (seen.has(id)) {
			continue;
		}
		seen.insert(id);
		for (int i = 0; i < connections.size(); i++) {
			const Dictionary connection = connections[i];
			if (String(connection.get("to", String())) == id) {
				stack.push_back(connection.get("from", String()));
			}
		}
	}
	return false;
}

bool StudioKimyaGraph::connect_nodes(Dictionary &r_shot, const String &p_from, const String &p_to, int p_port) {
	const Dictionary from = find_node(r_shot, p_from);
	const Dictionary to = find_node(r_shot, p_to);
	if (from.is_empty() || to.is_empty() || !has_output(from["type"]) || p_port < 0 || p_port >= get_input_count(to["type"])) {
		return false;
	}
	if (would_cycle(r_shot, p_from, p_to)) {
		return false;
	}
	disconnect_input(r_shot, p_to, p_port);
	Dictionary connection;
	connection["from"] = p_from;
	connection["to"] = p_to;
	connection["to_port"] = p_port;
	Array connections = _connections(r_shot);
	connections.push_back(connection);
	r_shot["connections"] = connections;
	return true;
}

void StudioKimyaGraph::disconnect_input(Dictionary &r_shot, const String &p_to, int p_port) {
	const Array connections = _connections(r_shot);
	Array kept;
	for (int i = 0; i < connections.size(); i++) {
		const Dictionary connection = connections[i];
		if (!(String(connection.get("to", String())) == p_to && int(connection.get("to_port", 0)) == p_port)) {
			kept.push_back(connection);
		}
	}
	r_shot["connections"] = kept;
}

void StudioKimyaGraph::remove_node(Dictionary &r_shot, const String &p_id) {
	const Array nodes = r_shot.get("nodes", Array());
	Array kept_nodes;
	for (int i = 0; i < nodes.size(); i++) {
		if (String(Dictionary(nodes[i]).get("id", String())) != p_id) {
			kept_nodes.push_back(nodes[i]);
		}
	}
	r_shot["nodes"] = kept_nodes;
	const Array connections = _connections(r_shot);
	Array kept;
	for (int i = 0; i < connections.size(); i++) {
		const Dictionary connection = connections[i];
		if (String(connection.get("from", String())) != p_id && String(connection.get("to", String())) != p_id) {
			kept.push_back(connection);
		}
	}
	r_shot["connections"] = kept;
}

// ---------------------------------------------------------------------------------------------
// Keyframes.

static Array _keys(const Dictionary &p_node, const String &p_param) {
	const Variant keyframes = p_node.get("keyframes", Variant());
	if (keyframes.get_type() != Variant::DICTIONARY) {
		return Array();
	}
	const Variant keys = Dictionary(keyframes).get(p_param, Variant());
	return keys.get_type() == Variant::ARRAY ? Array(keys) : Array();
}

static double _key_time(const Variant &p_key) {
	return double(Dictionary(p_key).get("t", 0.0));
}

// A stable insertion sort of dictionaries by a number field (lists here are short).
static void _sort_by(Array &r_list, const char *p_key) {
	for (int i = 1; i < r_list.size(); i++) {
		const Variant item = r_list[i];
		const double value = item.get_type() == Variant::DICTIONARY ? double(Dictionary(item).get(p_key, 0.0)) : 0.0;
		int j = i - 1;
		while (j >= 0 && r_list[j].get_type() == Variant::DICTIONARY && double(Dictionary(r_list[j]).get(p_key, 0.0)) > value) {
			r_list[j + 1] = r_list[j];
			j--;
		}
		r_list[j + 1] = item;
	}
}

void StudioKimyaGraph::sort_keys(Array &r_keys) {
	_sort_by(r_keys, "t");
}

int StudioKimyaGraph::find_key(const Dictionary &p_node, const String &p_param, double p_time) {
	const Array keys = _keys(p_node, p_param);
	for (int i = 0; i < keys.size(); i++) {
		if (Math::abs(_key_time(keys[i]) - p_time) < KEY_TIME_EPSILON) {
			return i;
		}
	}
	return -1;
}

bool StudioKimyaGraph::has_keys(const Dictionary &p_node, const String &p_param) {
	return !_keys(p_node, p_param).is_empty();
}

void StudioKimyaGraph::set_key(Dictionary &r_node, const String &p_param, double p_time, const Variant &p_value, const String &p_interp) {
	if (r_node.get("keyframes", Variant()).get_type() != Variant::DICTIONARY) {
		r_node["keyframes"] = Dictionary();
	}
	Dictionary keyframes = r_node["keyframes"];
	Array keys = _keys(r_node, p_param);
	const int index = find_key(r_node, p_param, p_time);
	Dictionary key = index >= 0 ? Dictionary(keys[index]).duplicate() : Dictionary(); // Keeps its handles.
	key["t"] = MAX(0.0, p_time);
	key["v"] = p_value.get_type() == Variant::ARRAY ? Variant(Array(p_value).duplicate()) : p_value;
	key["interp"] = !p_interp.is_empty() ? p_interp : (index >= 0 ? String(Dictionary(keys[index]).get("interp", "smooth")) : String("smooth"));
	if (p_value.get_type() == Variant::STRING) {
		key["interp"] = "stepped";
		key["restart_frame"] = bool(key.get("restart_frame", true));
	}
	if (index >= 0) {
		keys[index] = key;
	} else {
		keys.push_back(key);
		sort_keys(keys);
	}
	keyframes[p_param] = keys;
}

bool StudioKimyaGraph::remove_key(Dictionary &r_node, const String &p_param, double p_time) {
	const int index = find_key(r_node, p_param, p_time);
	if (index < 0) {
		return false;
	}
	Dictionary keyframes = r_node["keyframes"];
	Array keys = keyframes[p_param];
	keys.remove_at(index);
	if (keys.is_empty()) {
		keyframes.erase(p_param);
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
// Evaluation.

double StudioKimyaGraph::quantize_time(double p_time, double p_fps, int p_animate_on_n) {
	if (p_animate_on_n <= 1 || p_fps <= 0.0) {
		return p_time;
	}
	// The tiny bias keeps an exact frame time (frame / fps) from rounding down a whole step.
	return Math::floor(p_time * p_fps / p_animate_on_n + 1e-6) * p_animate_on_n / p_fps;
}

// The Catmull-Rom tangent (per second) at a key: zero for the first and last, so they ease.
static double _tangent(const Array &p_keys, int p_index, int p_component) {
	if (p_index <= 0 || p_index >= p_keys.size() - 1) {
		return 0.0;
	}
	Vector<double> before;
	Vector<double> after;
	if (!_comps(Dictionary(p_keys[p_index - 1]).get("v", Variant()), before) || !_comps(Dictionary(p_keys[p_index + 1]).get("v", Variant()), after) || p_component >= before.size() || p_component >= after.size()) {
		return 0.0;
	}
	const double span = _key_time(p_keys[p_index + 1]) - _key_time(p_keys[p_index - 1]);
	return span > 0.0 ? (after[p_component] - before[p_component]) / span : 0.0;
}

static double _component_of(const Variant &p_key, int p_component) {
	Vector<double> c;
	return _comps(Dictionary(p_key).get("v", Variant()), c) && p_component < c.size() ? c[p_component] : 0.0;
}

static bool _is_pair(const Variant &p_value) {
	if (p_value.get_type() != Variant::ARRAY) {
		return false;
	}
	const Array pair = p_value;
	return pair.size() == 2 && _is_number(pair[0]) && _is_number(pair[1]);
}

// The handle written in the file. A lone [dt, dv] on a vector key serves every component.
static bool _stored_handle(const Dictionary &p_key, int p_component, bool p_out, double &r_dt, double &r_dv) {
	Variant handle = p_key.get(p_out ? "out_handle" : "in_handle", Variant());
	if (!_is_pair(handle)) {
		if (handle.get_type() != Variant::ARRAY || p_component >= Array(handle).size() || !_is_pair(Array(handle)[p_component])) {
			return false;
		}
		handle = Array(handle)[p_component];
	}
	r_dt = double(Array(handle)[0]);
	r_dv = double(Array(handle)[1]);
	return true;
}

bool StudioKimyaGraph::get_handle(const Array &p_keys, int p_index, int p_component, bool p_out, double &r_dt, double &r_dv) {
	const int other = p_out ? p_index + 1 : p_index - 1;
	if (p_index < 0 || p_index >= p_keys.size() || other < 0 || other >= p_keys.size()) {
		return false;
	}
	const int first = MIN(p_index, other);
	const double span = _key_time(p_keys[first + 1]) - _key_time(p_keys[first]);
	const String interp = Dictionary(p_keys[first]).get("interp", "smooth");
	if (interp == "smooth" && _stored_handle(p_keys[p_index], p_component, p_out, r_dt, r_dv)) {
		r_dt = p_out ? CLAMP(r_dt, 0.0, span) : CLAMP(r_dt, -span, 0.0);
		return true;
	}
	double slope = _tangent(p_keys, p_index, p_component);
	if (interp == "linear") {
		slope = span > 0.0 ? (_component_of(p_keys[first + 1], p_component) - _component_of(p_keys[first], p_component)) / span : 0.0;
	} else if (interp == "stepped") {
		slope = 0.0;
	}
	r_dt = (p_out ? span : -span) / 3.0;
	r_dv = slope * r_dt;
	return true;
}

static void _store_handle(Dictionary &r_key, int p_component, bool p_out, double p_dt, double p_dv) {
	const String name = p_out ? "out_handle" : "in_handle";
	Array pair;
	pair.push_back(p_dt);
	pair.push_back(p_dv);
	const Variant value = r_key.get("v", Variant());
	if (value.get_type() != Variant::ARRAY) {
		r_key[name] = pair;
		return;
	}
	const Variant old = r_key.get(name, Variant());
	Array list;
	list.resize(Array(value).size());
	for (int c = 0; c < list.size(); c++) {
		if (_is_pair(old)) {
			list[c] = Array(old).duplicate();
		} else if (old.get_type() == Variant::ARRAY && c < Array(old).size()) {
			list[c] = Array(old)[c];
		}
	}
	if (p_component >= 0 && p_component < list.size()) {
		list[p_component] = pair;
	}
	r_key[name] = list;
}

void StudioKimyaGraph::set_handle(Array &r_keys, int p_index, int p_component, bool p_out, double p_dt, double p_dv, bool p_break) {
	const int other = p_out ? p_index + 1 : p_index - 1;
	if (p_index < 0 || p_index >= r_keys.size() || other < 0 || other >= r_keys.size()) {
		return;
	}
	const int first = MIN(p_index, other);
	const double span = _key_time(r_keys[first + 1]) - _key_time(r_keys[first]);
	const double dt = p_out ? CLAMP(p_dt, 0.0, span) : CLAMP(p_dt, -span, 0.0);
	// The other side is read before the segments turn smooth.
	double other_dt = 0.0;
	double other_dv = 0.0;
	const bool has_other = get_handle(r_keys, p_index, p_component, !p_out, other_dt, other_dv);
	Dictionary segment = r_keys[first];
	segment["interp"] = "smooth";
	Dictionary key = r_keys[p_index];
	_store_handle(key, p_component, p_out, dt, p_dv);
	if (p_break) {
		key["broken"] = true;
	}
	if (bool(key.get("broken", false)) || !has_other) {
		return;
	}
	const int other_first = p_out ? p_index - 1 : p_index;
	Dictionary other_segment = r_keys[other_first];
	if (String(other_segment.get("interp", "smooth")) != "smooth") {
		return; // A linear or stepped neighbour keeps its shape.
	}
	if (Math::abs(dt) > 1e-9) {
		_store_handle(key, p_component, !p_out, other_dt, other_dt * p_dv / dt);
	} else { // Vertical: the other side is vertical too, the other way up.
		_store_handle(key, p_component, !p_out, 0.0, (p_dv >= 0 ? -1.0 : 1.0) * Math::abs(other_dv));
	}
}

void StudioKimyaGraph::align_handles(Array &r_keys, int p_index) {
	if (p_index < 0 || p_index >= r_keys.size()) {
		return;
	}
	Dictionary key = r_keys[p_index];
	key.erase("broken");
	Vector<double> value;
	_comps(key.get("v", Variant()), value);
	for (int c = 0; c < value.size(); c++) {
		double dt = 0.0;
		double dv = 0.0;
		if (get_handle(r_keys, p_index, c, true, dt, dv)) {
			set_handle(r_keys, p_index, c, true, dt, dv, false);
		}
	}
}

// One component of a Bezier segment at p_time. The handles' times stay inside the segment, so time rises along
// the curve and bisection finds the one point at p_time.
static double _bezier_at(double p_time, double p_t0, double p_v0, double p_out_dt, double p_out_dv, double p_t1, double p_v1, double p_in_dt, double p_in_dv) {
	const auto cubic = [](double p_a, double p_b, double p_c, double p_d, double p_s) {
		const double r = 1.0 - p_s;
		return r * r * r * p_a + 3.0 * r * r * p_s * p_b + 3.0 * r * p_s * p_s * p_c + p_s * p_s * p_s * p_d;
	};
	double low = 0.0;
	double high = 1.0;
	for (int i = 0; i < 48; i++) {
		const double middle = (low + high) * 0.5;
		(cubic(p_t0, p_t0 + p_out_dt, p_t1 + p_in_dt, p_t1, middle) < p_time ? low : high) = middle;
	}
	return cubic(p_v0, p_v0 + p_out_dv, p_v1 + p_in_dv, p_v1, (low + high) * 0.5);
}

Variant StudioKimyaGraph::sample_curve(const Array &p_keys, double p_time) {
	const int count = p_keys.size();
	if (count == 0) {
		return Variant();
	}
	const Dictionary first = p_keys[0];
	const Dictionary last = p_keys[count - 1];
	if (p_time <= _key_time(first)) {
		return first.get("v", Variant());
	}
	if (p_time >= _key_time(last)) {
		return last.get("v", Variant());
	}
	int i = 0;
	while (i < count - 2 && _key_time(p_keys[i + 1]) <= p_time) {
		i++;
	}
	const Dictionary k0 = p_keys[i];
	const Dictionary k1 = p_keys[i + 1];
	const Variant v0 = k0.get("v", Variant());
	const String interp = k0.get("interp", "smooth");
	Vector<double> a;
	Vector<double> b;
	if (interp == "stepped" || !_comps(v0, a) || !_comps(k1.get("v", Variant()), b) || a.size() != b.size()) {
		return v0;
	}
	const double t0 = _key_time(k0);
	const double t1 = _key_time(k1);
	const double span = t1 - t0;
	if (span <= 0.0) {
		return k1.get("v", Variant());
	}
	const double u = (p_time - t0) / span;
	Vector<double> result;
	result.resize(a.size());
	if (interp == "linear") {
		for (int c = 0; c < a.size(); c++) {
			result.write[c] = a[c] + (b[c] - a[c]) * u;
		}
		return _from_comps(result, v0);
	}
	if (k0.has("out_handle") || k1.has("in_handle")) {
		for (int c = 0; c < a.size(); c++) {
			double out_dt = 0.0;
			double out_dv = 0.0;
			double in_dt = 0.0;
			double in_dv = 0.0;
			get_handle(p_keys, i, c, true, out_dt, out_dv);
			get_handle(p_keys, i + 1, c, false, in_dt, in_dv);
			result.write[c] = _bezier_at(p_time, t0, a[c], out_dt, out_dv, t1, b[c], in_dt, in_dv);
		}
		return _from_comps(result, v0);
	}
	// Smooth: cubic Hermite with Catmull-Rom tangents (per second) from the neighbouring keys; the first
	// and last keys ease in and out (zero tangent).
	Vector<double> before;
	Vector<double> after;
	const bool has_before = i > 0 && _comps(Dictionary(p_keys[i - 1]).get("v", Variant()), before) && before.size() == a.size();
	const bool has_after = i + 2 < count && _comps(Dictionary(p_keys[i + 2]).get("v", Variant()), after) && after.size() == a.size();
	const double t_before = has_before ? _key_time(p_keys[i - 1]) : t0;
	const double t_after = has_after ? _key_time(p_keys[i + 2]) : t1;
	const double u2 = u * u;
	const double u3 = u2 * u;
	const double h00 = 2 * u3 - 3 * u2 + 1;
	const double h10 = u3 - 2 * u2 + u;
	const double h01 = -2 * u3 + 3 * u2;
	const double h11 = u3 - u2;
	for (int c = 0; c < a.size(); c++) {
		const double m0 = (has_before && t1 > t_before) ? (b[c] - before[c]) / (t1 - t_before) : 0.0;
		const double m1 = (has_after && t_after > t0) ? (after[c] - a[c]) / (t_after - t0) : 0.0;
		result.write[c] = h00 * a[c] + h10 * span * m0 + h01 * b[c] + h11 * span * m1;
	}
	return _from_comps(result, v0);
}

static uint32_t _hash(uint32_t p_seed, int64_t p_cell, int p_component) {
	uint32_t x = p_seed * 0x9E3779B1u ^ uint32_t(p_cell) * 0x85EBCA6Bu ^ uint32_t(p_cell >> 32) * 0x27D4EB2Fu ^ uint32_t(p_component + 1) * 0xC2B2AE35u;
	x ^= x >> 16;
	x *= 0x7FEB352Du;
	x ^= x >> 15;
	x *= 0x846CA68Bu;
	x ^= x >> 16;
	return x;
}

double StudioKimyaGraph::noise(int p_seed, double p_x, int p_component) {
	const double cell = Math::floor(p_x);
	const double f = p_x - cell;
	const double s = f * f * (3.0 - 2.0 * f);
	const double a = _hash(uint32_t(p_seed), int64_t(cell), p_component) / 4294967295.0 * 2.0 - 1.0;
	const double b = _hash(uint32_t(p_seed), int64_t(cell) + 1, p_component) / 4294967295.0 * 2.0 - 1.0;
	return a + (b - a) * s;
}

// A recursive-descent parser for evaluate_expression(). It only computes numbers; it can't reach objects,
// files or engine functions.
struct KimyaExpressionParser {
	String text;
	int pos = 0;
	int depth = 0;
	const HashMap<String, double> *vars = nullptr;
	String error;

	bool fail(const String &p_message) {
		if (error.is_empty()) {
			error = p_message;
		}
		return false;
	}
	char32_t peek() {
		while (pos < text.length() && (text[pos] == ' ' || text[pos] == '\t')) {
			pos++;
		}
		return pos < text.length() ? text[pos] : 0;
	}
	bool parse_expression(double &r_value) {
		if (++depth > 64) {
			return fail(TTR("The expression is nested too deeply."));
		}
		double value = 0;
		if (!parse_term(value)) {
			return false;
		}
		for (char32_t c = peek(); c == '+' || c == '-'; c = peek()) {
			pos++;
			double rhs = 0;
			if (!parse_term(rhs)) {
				return false;
			}
			value = c == '+' ? value + rhs : value - rhs;
		}
		depth--;
		r_value = value;
		return true;
	}
	bool parse_term(double &r_value) {
		double value = 0;
		if (!parse_unary(value)) {
			return false;
		}
		for (char32_t c = peek(); c == '*' || c == '/' || c == '%'; c = peek()) {
			pos++;
			double rhs = 0;
			if (!parse_unary(rhs)) {
				return false;
			}
			value = c == '*' ? value * rhs : (c == '/' ? value / rhs : Math::fmod(value, rhs));
		}
		r_value = value;
		return true;
	}
	bool parse_unary(double &r_value) {
		const char32_t c = peek();
		if (c == '-' || c == '+') {
			pos++;
			if (++depth > 64) {
				return fail(TTR("The expression is nested too deeply."));
			}
			const bool ok = parse_unary(r_value);
			depth--;
			r_value = c == '-' ? -r_value : r_value;
			return ok;
		}
		if (!parse_primary(r_value)) {
			return false;
		}
		if (peek() == '^') { // Right-associative, and binds tighter than a leading minus: -2^2 is -4.
			pos++;
			double exponent = 0;
			if (!parse_unary(exponent)) {
				return false;
			}
			r_value = Math::pow(r_value, exponent);
		}
		return true;
	}
	bool parse_primary(double &r_value) {
		const char32_t c = peek();
		if (c == '(') {
			pos++;
			if (!parse_expression(r_value)) {
				return false;
			}
			if (peek() != ')') {
				return fail(TTR("A ) is missing."));
			}
			pos++;
			return true;
		}
		if (is_digit(c) || c == '.') {
			const int start = pos;
			while (pos < text.length() && (is_digit(text[pos]) || text[pos] == '.')) {
				pos++;
			}
			if (pos < text.length() && (text[pos] == 'e' || text[pos] == 'E')) {
				int p = pos + 1;
				if (p < text.length() && (text[p] == '+' || text[p] == '-')) {
					p++;
				}
				if (p < text.length() && is_digit(text[p])) {
					pos = p;
					while (pos < text.length() && is_digit(text[pos])) {
						pos++;
					}
				}
			}
			const String number = text.substr(start, pos - start);
			if (!number.is_valid_float()) {
				return fail(vformat(TTR("\"%s\" isn't a number."), number));
			}
			r_value = number.to_float();
			return true;
		}
		if (is_ascii_alphabet_char(c) || c == '_') {
			const int start = pos;
			while (pos < text.length() && (is_ascii_alphanumeric_char(text[pos]) || text[pos] == '_')) {
				pos++;
			}
			const String name = text.substr(start, pos - start);
			if (peek() == '(') {
				pos++;
				Vector<double> args;
				if (peek() != ')') {
					while (true) {
						double arg = 0;
						if (!parse_expression(arg)) {
							return false;
						}
						args.push_back(arg);
						if (peek() == ',') {
							pos++;
							continue;
						}
						break;
					}
				}
				if (peek() != ')') {
					return fail(TTR("A ) is missing."));
				}
				pos++;
				return call(name, args, r_value);
			}
			if (vars && vars->has(name)) {
				r_value = (*vars)[name];
				return true;
			}
			if (name == "pi") {
				r_value = Math::PI;
				return true;
			}
			if (name == "tau") {
				r_value = Math::TAU;
				return true;
			}
			return fail(vformat(TTR("Unknown name \"%s\"."), name));
		}
		return c == 0 ? fail(TTR("The expression ends too soon.")) : fail(vformat(TTR("Unexpected \"%s\"."), String::chr(c)));
	}
	bool call(const String &p_name, const Vector<double> &p_args, double &r_value) {
		const int n = p_args.size();
		const double a = n > 0 ? p_args[0] : 0.0;
		const double b = n > 1 ? p_args[1] : 0.0;
		const double c = n > 2 ? p_args[2] : 0.0;
		struct Unary {
			const char *name;
			double (*fn)(double);
		};
		static const Unary unary[] = {
			{ "sin", [](double x) { return Math::sin(x); } },
			{ "cos", [](double x) { return Math::cos(x); } },
			{ "tan", [](double x) { return Math::tan(x); } },
			{ "asin", [](double x) { return Math::asin(x); } },
			{ "acos", [](double x) { return Math::acos(x); } },
			{ "atan", [](double x) { return Math::atan(x); } },
			{ "abs", [](double x) { return Math::abs(x); } },
			{ "floor", [](double x) { return Math::floor(x); } },
			{ "ceil", [](double x) { return Math::ceil(x); } },
			{ "round", [](double x) { return Math::round(x); } },
			{ "sqrt", [](double x) { return Math::sqrt(x); } },
			{ "exp", [](double x) { return Math::exp(x); } },
			{ "log", [](double x) { return Math::log(x); } },
			{ "sign", [](double x) { return double(SIGN(x)); } },
			{ "frac", [](double x) { return x - Math::floor(x); } },
		};
		for (const Unary &u : unary) {
			if (p_name == u.name) {
				if (n != 1) {
					return fail(vformat(TTR("%s() takes 1 value."), p_name));
				}
				r_value = u.fn(a);
				return true;
			}
		}
		if (p_name == "noise") {
			if (n < 1 || n > 2) {
				return fail(TTR("noise() takes 1 or 2 values (x, seed)."));
			}
			r_value = StudioKimyaGraph::noise(n > 1 ? int(b) : 0, a);
			return true;
		}
		const bool two = p_name == "atan2" || p_name == "pow" || p_name == "min" || p_name == "max" || p_name == "fmod" || p_name == "step";
		const bool three = p_name == "clamp" || p_name == "lerp" || p_name == "smoothstep";
		if (!two && !three) {
			return fail(vformat(TTR("Unknown function \"%s\"."), p_name));
		}
		if (n != (two ? 2 : 3)) {
			return fail(vformat(TTR("%s() takes %d values."), p_name, two ? 2 : 3));
		}
		if (p_name == "atan2") {
			r_value = Math::atan2(a, b);
		} else if (p_name == "pow") {
			r_value = Math::pow(a, b);
		} else if (p_name == "min") {
			r_value = MIN(a, b);
		} else if (p_name == "max") {
			r_value = MAX(a, b);
		} else if (p_name == "fmod") {
			r_value = Math::fmod(a, b);
		} else if (p_name == "step") {
			r_value = b < a ? 0.0 : 1.0; // step(edge, x).
		} else if (p_name == "clamp") {
			r_value = CLAMP(a, b, c);
		} else if (p_name == "lerp") {
			r_value = a + (b - a) * c;
		} else {
			const double t = CLAMP((c - a) / (b - a), 0.0, 1.0); // smoothstep(from, to, x).
			r_value = t * t * (3.0 - 2.0 * t);
		}
		return true;
	}
};

bool StudioKimyaGraph::evaluate_expression(const String &p_expression, const HashMap<String, double> &p_vars, double &r_value, String &r_error) {
	if (p_expression.length() > 1024) {
		r_error = TTR("The expression is too long.");
		return false;
	}
	KimyaExpressionParser parser;
	parser.text = p_expression;
	parser.vars = &p_vars;
	double value = 0;
	if (!parser.parse_expression(value)) {
		r_error = parser.error;
		return false;
	}
	if (parser.peek() != 0) {
		r_error = vformat(TTR("Unexpected \"%s\"."), p_expression.substr(parser.pos));
		return false;
	}
	if (Math::is_nan(value) || Math::is_inf(value)) {
		r_error = TTR("The expression isn't a finite number here.");
		return false;
	}
	r_value = value;
	r_error = String();
	return true;
}

static Variant _evaluate(const Dictionary &p_shot, const Dictionary &p_node, const String &p_param, double p_time, double p_fps, int p_depth);

static Vector3 _eval_vec3(const Dictionary &p_shot, const Dictionary &p_node, const String &p_param, double p_time, double p_fps, int p_depth, const Vector3 &p_default) {
	return _to_vec3(_evaluate(p_shot, p_node, p_param, p_time, p_fps, p_depth), p_default);
}

static Vector3 _path_point(const Array &p_points, double p_u, bool p_smooth) {
	Vector<Vector3> points;
	for (int i = 0; i < p_points.size(); i++) {
		points.push_back(_to_vec3(p_points[i], Vector3()));
	}
	if (points.size() == 1) {
		return points[0];
	}
	const double segment = p_u * (points.size() - 1);
	const int i = CLAMP(int(Math::floor(segment)), 0, points.size() - 2);
	const real_t f = real_t(segment - i);
	if (!p_smooth) {
		return points[i].lerp(points[i + 1], f);
	}
	const Vector3 before = i > 0 ? points[i - 1] : points[i];
	const Vector3 after = i + 2 < points.size() ? points[i + 2] : points[i + 1];
	return points[i].cubic_interpolate(points[i + 1], before, after, f);
}

String StudioKimyaGraph::animation_at(const Dictionary &p_node, double p_time, double p_fps, double &r_elapsed) {
	const Variant params = p_node.get("params", Variant());
	String name = params.get_type() == Variant::DICTIONARY ? String(Dictionary(params).get(ANIMATION_PARAM, "idle")) : String("idle");
	const double t = quantize_time(p_time, p_fps, int(p_node.get("animate_on_n", 1)));
	const Array keys = _keys(p_node, ANIMATION_PARAM);
	double start = 0.0;
	for (int i = 0; i < keys.size(); i++) {
		const Dictionary key = keys[i];
		if (_key_time(key) > t + KEY_TIME_EPSILON) {
			break;
		}
		name = key.get("v", name);
		if (bool(key.get("restart_frame", true))) {
			start = _key_time(key);
		}
	}
	r_elapsed = MAX(0.0, t - start);
	return name;
}

static Variant _evaluate(const Dictionary &p_shot, const Dictionary &p_node, const String &p_param, double p_time, double p_fps, int p_depth) {
	if (p_param == StudioKimyaGraph::ANIMATION_PARAM && String(p_node.get("type", String())) == "character") {
		double elapsed = 0.0;
		return StudioKimyaGraph::animation_at(p_node, p_time, p_fps, elapsed); // Before its first key the parameter, not that key.
	}
	const Variant params_value = p_node.get("params", Variant());
	const Dictionary params = params_value.get_type() == Variant::DICTIONARY ? Dictionary(params_value) : Dictionary();
	Variant value = params.get(p_param, Variant());
	const double t = StudioKimyaGraph::quantize_time(p_time, p_fps, int(p_node.get("animate_on_n", 1)));
	const Array keys = _keys(p_node, p_param);
	if (!keys.is_empty()) {
		const Variant keyed = StudioKimyaGraph::sample_curve(keys, t);
		if (keyed.get_type() != Variant::NIL) {
			value = keyed;
		}
	}
	Vector<double> v;
	if (!_comps(value, v)) {
		return value;
	}
	const Variant modifiers_value = p_node.get("modifiers", Variant());
	const Array modifiers = modifiers_value.get_type() == Variant::ARRAY ? Array(modifiers_value) : Array();
	for (int m = 0; m < modifiers.size(); m++) {
		if (modifiers[m].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary modifier = modifiers[m];
		if (String(modifier.get("param", String())) != p_param || !bool(modifier.get("enabled", true))) {
			continue;
		}
		const String type = modifier.get("type", String());
		if (type == "shake") {
			const double amplitude = modifier.get("amplitude", 0.05);
			const double frequency = MAX(0.0, double(modifier.get("frequency", 8.0)));
			const int seed = modifier.get("seed", 1);
			for (int c = 0; c < v.size(); c++) {
				v.write[c] += amplitude * StudioKimyaGraph::noise(seed, t * frequency, c);
			}
		} else if (type == "expression") {
			HashMap<String, double> vars;
			vars["t"] = t;
			vars["fps"] = p_fps;
			vars["frame"] = Math::floor(t * p_fps + 1e-6);
			vars["duration"] = double(p_shot.get("duration", 5.0));
			const int component = modifier.get("component", -1);
			for (int c = 0; c < v.size(); c++) {
				if (component >= 0 && c != component) {
					continue;
				}
				vars["value"] = v[c];
				vars["i"] = c;
				double result = 0;
				String error;
				if (StudioKimyaGraph::evaluate_expression(modifier.get("expression", "value"), vars, result, error)) {
					v.write[c] = result;
				}
			}
		} else if (type == "path" && v.size() >= 3) {
			const Variant points = modifier.get("points", Variant());
			if (points.get_type() != Variant::ARRAY || Array(points).is_empty()) {
				continue;
			}
			const double duration = MAX(double(modifier.get("duration", 2.0)), 1e-6);
			double u = (t - double(modifier.get("start", 0.0))) / duration;
			u = bool(modifier.get("loop", false)) ? u - Math::floor(u) : CLAMP(u, 0.0, 1.0);
			const Vector3 point = _path_point(points, u, modifier.get("smooth", true));
			const bool relative = modifier.get("relative", false);
			for (int c = 0; c < 3; c++) {
				v.write[c] = relative ? v[c] + point[c] : point[c];
			}
		} else if ((type == "follow" || type == "look_at") && v.size() >= 3 && p_depth < MAX_EVAL_DEPTH) {
			// shortcut: targets are read from their own position parameter, not their world position under
			// upstream Transforms; good while followed nodes sit at the top of their branch.
			const Dictionary target = StudioKimyaGraph::find_node(p_shot, modifier.get("target", String()));
			if (target.is_empty() || String(target.get("id", String())) == String(p_node.get("id", String()))) {
				continue;
			}
			const Vector3 target_position = _eval_vec3(p_shot, target, "position", p_time, p_fps, p_depth + 1, Vector3());
			if (type == "follow") {
				const Vector3 position = target_position + _to_vec3(modifier.get("offset", Variant()), Vector3());
				for (int c = 0; c < 3; c++) {
					v.write[c] = position[c];
				}
				continue;
			}
			const Vector3 own = _eval_vec3(p_shot, p_node, "position", p_time, p_fps, p_depth + 1, Vector3());
			const Vector3 direction = target_position - own;
			if (direction.length() < 1e-5) {
				continue;
			}
			const Vector3 up = Math::abs(direction.normalized().y) > 0.999 ? Vector3(0, 0, -1) : Vector3(0, 1, 0);
			const Vector3 euler = Basis::looking_at(direction, up).get_euler();
			for (int c = 0; c < 3; c++) {
				v.write[c] = Math::rad_to_deg(euler[c]);
			}
		}
	}
	return _from_comps(v, value);
}

Variant StudioKimyaGraph::evaluate(const Dictionary &p_shot, const Dictionary &p_node, const String &p_param, double p_time, double p_fps) {
	return _evaluate(p_shot, p_node, p_param, p_time, p_fps, 0);
}

// ---------------------------------------------------------------------------------------------
// Building.

static Dictionary _params(const Dictionary &p_node) {
	const Variant params = p_node.get("params", Variant());
	return params.get_type() == Variant::DICTIONARY ? Dictionary(params) : Dictionary();
}

static Dictionary _read_json(const String &p_path) {
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(FileAccess::get_file_as_string(p_path)) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		return Dictionary();
	}
	return json->get_data();
}

// ---------------------------------------------------------------------------------------------
// ImagePlane and ImageOverlay (see KIMYA_SPEC.md, "ImagePlane and ImageOverlay").

// A picture as a texture: imported when the editor knows it, else read from the file.
static Ref<Texture2D> _load_image_texture(const String &p_path) {
	Ref<Texture2D> texture;
	if (p_path.is_empty()) {
		return texture;
	}
	if (p_path.begins_with("res://") && ResourceLoader::exists(p_path, "Texture2D")) {
		texture = ResourceLoader::load(p_path, "Texture2D");
	}
	if (texture.is_null()) { // Not imported yet, or outside the project.
		Ref<Image> image;
		image.instantiate();
		if (image->load(ProjectSettings::get_singleton()->globalize_path(p_path)) == OK && !image->is_empty()) {
			texture = ImageTexture::create_from_image(image);
		}
	}
	return (texture.is_valid() && texture->get_width() > 0 && texture->get_height() > 0) ? texture : Ref<Texture2D>();
}

Size2i StudioKimyaGraph::get_image_size(const String &p_path) {
	const Ref<Texture2D> texture = _load_image_texture(p_path);
	return texture.is_valid() ? Size2i(texture->get_width(), texture->get_height()) : Size2i();
}

static BaseMaterial3D::BillboardMode _billboard_of(const String &p_mode) {
	return p_mode == "enabled" ? BaseMaterial3D::BILLBOARD_ENABLED : (p_mode == "fixed_y" ? BaseMaterial3D::BILLBOARD_FIXED_Y : BaseMaterial3D::BILLBOARD_DISABLED);
}

// The picture's quad. Everything structural is set here; the keyed values (opacity, tint, emission, size) are
// applied each frame by _apply_image_plane().
static MeshInstance3D *_build_image_plane(const Dictionary &p_params, const Ref<Texture2D> &p_texture) {
	MeshInstance3D *plane = memnew(MeshInstance3D);
	plane->set_name("Image");
	Ref<QuadMesh> quad;
	quad.instantiate();
	quad->set_size(Size2(MAX(double(p_params.get("width_m", 4.0)), 0.001), MAX(double(p_params.get("height_m", 2.25)), 0.001)));
	plane->set_mesh(quad);
	const bool shaded = p_params.get("shaded", true);
	const bool discard = String(p_params.get("alpha_cut", "blend")) == "discard";
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_shading_mode(shaded ? BaseMaterial3D::SHADING_MODE_PER_PIXEL : BaseMaterial3D::SHADING_MODE_UNSHADED);
	material->set_cull_mode(bool(p_params.get("double_sided", true)) ? BaseMaterial3D::CULL_DISABLED : BaseMaterial3D::CULL_BACK);
	material->set_billboard_mode(_billboard_of(p_params.get("billboard_mode", "disabled")));
	material->set_flag(BaseMaterial3D::FLAG_BILLBOARD_KEEP_SCALE, true);
	material->set_texture_filter(bool(p_params.get("filter_nearest", false)) ? BaseMaterial3D::TEXTURE_FILTER_NEAREST : BaseMaterial3D::TEXTURE_FILTER_LINEAR_WITH_MIPMAPS);
	if (discard) {
		material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA_SCISSOR);
		material->set_alpha_scissor_threshold(0.5);
	} else {
		material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	}
	material->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, p_texture);
	material->set_texture(BaseMaterial3D::TEXTURE_EMISSION, p_texture);
	// Flipping is a mirrored UV window.
	const bool flip_h = p_params.get("flip_h", false);
	const bool flip_v = p_params.get("flip_v", false);
	material->set_uv1_scale(Vector3(flip_h ? -1 : 1, flip_v ? -1 : 1, 1));
	material->set_uv1_offset(Vector3(flip_h ? 1 : 0, flip_v ? 1 : 0, 0));
	plane->set_material_override(material);
	// Unshaded pictures are flat: no shadow. A lit one casts a shadow only when it is cut out (alpha scissor); a
	// blended one would shadow its whole rectangle.
	plane->set_cast_shadows_setting((shaded && discard) ? GeometryInstance3D::SHADOW_CASTING_SETTING_DOUBLE_SIDED : GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	plane->set_visible(p_texture.is_valid());
	return plane;
}

static void _apply_image_plane(Node3D *p_holder, const Dictionary &p_shot, const Dictionary &p_node, double p_time, double p_fps) {
	MeshInstance3D *plane = Object::cast_to<MeshInstance3D>(p_holder->get_node_or_null(NodePath("Image")));
	if (!plane) {
		return;
	}
	const Ref<QuadMesh> quad = plane->get_mesh();
	const Ref<StandardMaterial3D> material = plane->get_material_override();
	if (quad.is_null() || material.is_null()) {
		return;
	}
	const Dictionary params = _params(p_node);
	const auto number = [&](const char *p_name) {
		return double(StudioKimyaGraph::evaluate(p_shot, p_node, p_name, p_time, p_fps));
	};
	const double width = MAX(number("width_m"), 0.001);
	const double height = MAX(number("height_m"), 0.001);
	if (!quad->get_size().is_equal_approx(Size2(width, height))) {
		quad->set_size(Size2(width, height));
	}
	const Vector3 center = String(params.get("pivot", "center")) == "bottom_center" ? Vector3(0, height * 0.5, 0) : Vector3();
	if (!quad->get_center_offset().is_equal_approx(center)) {
		quad->set_center_offset(center);
	}
	Color tint = _to_color(StudioKimyaGraph::evaluate(p_shot, p_node, "tint", p_time, p_fps), Color(1, 1, 1));
	tint.a *= CLAMP(number("opacity"), 0.0, 1.0);
	material->set_albedo(tint);
	const double energy = CLAMP(number("emission_energy"), 0.0, 8.0);
	material->set_feature(BaseMaterial3D::FEATURE_EMISSION, energy > 0.0);
	material->set_emission(_to_color(StudioKimyaGraph::evaluate(p_shot, p_node, "emission_color", p_time, p_fps), Color(1, 1, 1)));
	material->set_emission_energy_multiplier(energy);
}

// A flat picture in the frame: Overlay (CanvasLayer) / Root (the frame's rectangle) / Image.
static Node *_build_image_overlay(const Dictionary &p_params, const Ref<Texture2D> &p_texture) {
	CanvasLayer *layer = memnew(CanvasLayer);
	layer->set_name("Overlay");
	layer->set_layer(int(p_params.get("z_order", 0)));
	Control *root = memnew(Control);
	root->set_name("Root");
	root->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	layer->add_child(root);
	TextureRect *image = memnew(TextureRect);
	image->set_name("Image");
	image->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	image->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
	image->set_stretch_mode(TextureRect::STRETCH_SCALE);
	image->set_texture(p_texture);
	image->set_visible(p_texture.is_valid());
	root->add_child(image);
	return layer;
}

static constexpr double IMAGE_OVERLAY_DESIGN_HEIGHT = 1080.0; // pixel_size and offset_px count pixels of a 1080-line frame.

static void _apply_image_overlay(Node3D *p_holder, const Dictionary &p_shot, const Dictionary &p_node, double p_time, double p_fps) {
	CanvasLayer *layer = Object::cast_to<CanvasLayer>(p_holder->get_node_or_null(NodePath("Overlay")));
	Control *root = Object::cast_to<Control>(p_holder->get_node_or_null(NodePath("Overlay/Root")));
	TextureRect *image = Object::cast_to<TextureRect>(p_holder->get_node_or_null(NodePath("Overlay/Root/Image")));
	const Viewport *viewport = p_holder->get_viewport();
	if (!layer || !root || !image || !viewport) {
		return;
	}
	const Dictionary params = _params(p_node);
	const auto number = [&](const char *p_name) {
		return double(StudioKimyaGraph::evaluate(p_shot, p_node, p_name, p_time, p_fps));
	};
	layer->set_layer(int(Math::round(number("z_order"))));
	// A viewer wider or taller than the output marks the output's rectangle ("kimya_frame"); a render doesn't.
	Rect2 frame(Point2(), viewport->get_visible_rect().size);
	if (viewport->has_meta("kimya_frame")) {
		frame = viewport->get_meta("kimya_frame");
		root->set_clip_contents(true);
	}
	root->set_position(frame.position);
	root->set_size(frame.size);
	const Ref<Texture2D> texture = image->get_texture();
	if (texture.is_null() || texture->get_width() <= 0 || texture->get_height() <= 0) {
		image->set_visible(false);
		return;
	}
	image->set_visible(true);
	const Vector2 pixels(texture->get_width(), texture->get_height());
	const double k = MAX(double(frame.size.y), 1.0) / IMAGE_OVERLAY_DESIGN_HEIGHT;
	const String fit = params.get("fit_mode", "contain");
	Vector2 size = frame.size;
	if (fit == "contain") {
		size = pixels * MIN(frame.size.x / pixels.x, frame.size.y / pixels.y);
	} else if (fit == "cover") {
		size = pixels * MAX(frame.size.x / pixels.x, frame.size.y / pixels.y);
	} else if (fit == "pixel_size") {
		size = pixels * k;
	}
	Vector<double> offset;
	Vector<double> scale;
	_comps(StudioKimyaGraph::evaluate(p_shot, p_node, "offset_px", p_time, p_fps), offset);
	_comps(StudioKimyaGraph::evaluate(p_shot, p_node, "scale", p_time, p_fps), scale);
	const Vector2 shift = offset.size() >= 2 ? Vector2(offset[0], offset[1]) * k : Vector2();
	const Vector2 factor = scale.size() >= 2 ? Vector2(scale[0], scale[1]) : Vector2(1, 1);
	image->set_size(size);
	image->set_pivot_offset(size * 0.5);
	image->set_position(frame.size * 0.5 - size * 0.5 + shift);
	image->set_scale(factor);
	image->set_rotation(Math::deg_to_rad(number("rotation_deg")));
	image->set_texture_filter(bool(params.get("filter_nearest", false)) ? CanvasItem::TEXTURE_FILTER_NEAREST : CanvasItem::TEXTURE_FILTER_LINEAR_WITH_MIPMAPS);
	Color tint = _to_color(StudioKimyaGraph::evaluate(p_shot, p_node, "tint", p_time, p_fps), Color(1, 1, 1));
	tint.a *= CLAMP(number("opacity"), 0.0, 1.0);
	image->set_modulate(tint);
}

static Node3D *_build_asset(const Dictionary &p_node, StudioKimyaGraph::Build &r_build) {
	const Dictionary params = _params(p_node);
	const String name = p_node.get("name", String());
	const String kind = params.get("asset_kind", "prop");
	if (kind == "tile") {
		const String tileset_id = params.get("tileset_id", String());
		const Array tilesets = StudioTiles::load_tilesets();
		for (int i = 0; i < tilesets.size(); i++) {
			const Dictionary tileset = tilesets[i];
			if (String(tileset.get("id", String())) != tileset_id) {
				continue;
			}
			const int width = MAX(1, int(tileset.get("tile_width", 16)));
			const int height = MAX(1, int(tileset.get("tile_height", 16)));
			const int margin = tileset.get("margin", 0);
			const int spacing = tileset.get("spacing", 0);
			const int column = MAX(0, int(params.get("tile_column", 0)));
			const int row = MAX(0, int(params.get("tile_row", 0)));
			Dictionary object = StudioScene3D::default_object("tile_3d");
			object["tileset_id"] = tileset_id;
			object["texture_path"] = tileset.get("path", String());
			Array uv_rect;
			uv_rect.push_back(margin + column * (width + spacing));
			uv_rect.push_back(margin + row * (height + spacing));
			uv_rect.push_back(width);
			uv_rect.push_back(height);
			object["uv_rect"] = uv_rect;
			object["orientation"] = params.get("tile_orientation", "floor");
			return StudioTiles::make_tile(object);
		}
		r_build.problems.push_back(vformat(TTR("%s: tileset \"%s\" isn't in res://data/tilesets.json."), name, tileset_id));
		return nullptr;
	}
	const String source = params.get("source", String());
	if (source.is_empty()) {
		r_build.problems.push_back(vformat(TTR("%s: no file chosen."), name));
		return nullptr;
	}
	if (!FileAccess::exists(source)) {
		r_build.problems.push_back(vformat(TTR("%s: %s doesn't exist."), name, source));
		return nullptr;
	}
	if (kind == "scene") {
		const Dictionary data = _read_json(source);
		if (!StudioScene3D::is_3d(data)) {
			r_build.problems.push_back(vformat(TTR("%s: %s isn't a 3D scene."), name, source));
			return nullptr;
		}
		const Dictionary scene = StudioScene3D::normalize(data);
		if (r_build.environment.is_null()) {
			r_build.environment = StudioScene3D::make_environment(scene); // A Light's preset takes over (see _build_node).
		}
		return StudioScene3D::build(scene);
	}
	const String extension = source.get_extension().to_lower();
	if (extension == "png" || extension == "jpg" || extension == "jpeg" || extension == "webp") {
		// A picture stands 2 m tall; the node's scale sizes it.
		Ref<Texture2D> texture;
		if (ResourceLoader::exists(source, "Texture2D")) {
			texture = ResourceLoader::load(source, "Texture2D");
		}
		if (texture.is_null()) { // Not imported yet.
			Ref<Image> image;
			image.instantiate();
			if (image->load(ProjectSettings::get_singleton()->globalize_path(source)) == OK) {
				texture = ImageTexture::create_from_image(image);
			}
		}
		if (texture.is_null() || texture->get_height() <= 0) {
			r_build.problems.push_back(vformat(TTR("%s: %s can't be loaded."), name, source));
			return nullptr;
		}
		Sprite3D *sprite = memnew(Sprite3D);
		sprite->set_texture(texture);
		sprite->set_pixel_size(2.0 / texture->get_height());
		sprite->set_position(Vector3(0, 1, 0));
		Node3D *holder = memnew(Node3D);
		holder->add_child(sprite);
		return holder;
	}
	if (extension == "glb") {
		Node3D *glb = StudioPropBuilder::build_glb(source, false);
		if (!glb) {
			r_build.problems.push_back(vformat(TTR("%s: %s can't be loaded."), name, source));
		}
		return glb;
	}
	const Dictionary prop = StudioPropBuilder::read_prop(source);
	if (prop.is_empty()) {
		r_build.problems.push_back(vformat(TTR("%s: %s isn't a prop."), name, source));
		return nullptr;
	}
	return StudioPropBuilder::build(prop);
}

static Node3D *_build_node(const Dictionary &p_shot, const String &p_id, StudioKimyaGraph::Build &r_build, HashSet<String> &r_stack) {
	const Dictionary node = StudioKimyaGraph::find_node(p_shot, p_id);
	if (node.is_empty() || r_stack.has(p_id)) {
		return nullptr;
	}
	const String type = node.get("type", String());
	const Dictionary params = _params(node);
	Node3D *holder = memnew(Node3D);
	holder->set_name(p_id.validate_node_name());
	holder->set_meta("kimya_node", p_id);
	Node3D *input_parent = holder;
	if (type == "asset") {
		if (Node3D *content = _build_asset(node, r_build)) {
			holder->add_child(content);
		}
	} else if (type == "character") {
		Sprite3D *sprite = memnew(Sprite3D);
		sprite->set_name("Sprite");
		StudioScene3D::configure_sprite(sprite, true);
		sprite->set_draw_flag(SpriteBase3D::FLAG_SHADED, true);
		sprite->set_centered(true);
		holder->add_child(sprite);
	} else if (type == "light") {
		const String light_type = params.get("light_type", "directional");
		Light3D *light = nullptr;
		if (light_type == "omni" || light_type == "spot") {
			// The prop builder's light, so shadows and god rays are set up as for props and scenes.
			Dictionary data;
			data["name"] = "Light";
			data["type"] = light_type;
			data["color"] = "#" + _to_color(params.get("color", Variant()), Color(1, 1, 1)).to_html(false);
			data["energy"] = params.get("energy", 1.0);
			data["range"] = params.get("range", 10.0);
			data["spot_angle"] = params.get("spot_angle", 45.0);
			data["shadow_enabled"] = params.get("shadow", true);
			data["god_ray"] = params.get("god_ray", false);
			data["ray_opacity"] = params.get("ray_opacity", 0.25);
			light = StudioPropBuilder::make_light(data);
		} else {
			light = memnew(DirectionalLight3D);
			light->set_shadow(params.get("shadow", true));
		}
		light->set_name("Light");
		holder->add_child(light);
		const String preset_id = params.get("preset", String());
		const Dictionary preset = preset_id.is_empty() ? Dictionary() : StudioLightingPresets::find(preset_id);
		if (!preset.is_empty()) {
			Dictionary scene;
			scene["environment"] = preset.get("environment", Dictionary());
			r_build.environment = StudioScene3D::make_environment(scene);
		} else if (!preset_id.is_empty()) {
			r_build.problems.push_back(vformat(TTR("%s: lighting preset \"%s\" doesn't exist."), String(node.get("name", p_id)), preset_id));
		}
	} else if (type == "camera") {
		Camera3D *camera = memnew(Camera3D);
		camera->set_name("Camera");
		holder->add_child(camera);
		if (!r_build.camera) {
			r_build.camera = camera;
			r_build.camera_node = p_id;
		}
	} else if (type == "transform") {
		input_parent = memnew(Node3D);
		input_parent->set_name("Pivot");
		holder->add_child(input_parent);
	} else if (type == "puppet") {
		String problem;
		if (Node3D *puppet = StudioKimyaPuppet::build(params.get("puppet_id", String()), problem)) {
			holder->add_child(puppet);
		}
		if (!problem.is_empty()) {
			r_build.problems.push_back(vformat("%s: %s", String(node.get("name", p_id)), problem));
		}
	} else if (type == "text3d") {
		Node3D *glyphs = memnew(Node3D);
		glyphs->set_name("Glyphs");
		holder->add_child(glyphs);
	} else if (type == "video_plane") {
		String problem;
		const String playable = StudioKimyaVideo::resolve(params.get("video_path", String()), problem);
		StudioKimyaVideoPlane *plane = memnew(StudioKimyaVideoPlane);
		plane->set_name("Video");
		holder->add_child(plane);
		if (!plane->open(playable, params.get("shaded", false), params.get("chroma_key", false), params.get("billboard", "disabled")) && problem.is_empty()) {
			problem = vformat(TTR("%s can't be played."), playable);
		}
		if (!problem.is_empty()) {
			r_build.problems.push_back(vformat("%s: %s", String(node.get("name", p_id)), problem));
		}
	} else if (type == "image_plane" || type == "image_overlay") {
		const String path = params.get("texture_path", String());
		const Ref<Texture2D> texture = _load_image_texture(path);
		holder->add_child(type == "image_plane" ? static_cast<Node *>(_build_image_plane(params, texture)) : _build_image_overlay(params, texture));
		if (path.is_empty()) {
			r_build.problems.push_back(vformat(TTR("%s: no image chosen."), String(node.get("name", p_id))));
		} else if (texture.is_null()) {
			r_build.problems.push_back(vformat(TTR("%s: %s can't be loaded."), String(node.get("name", p_id)), path));
		}
	} else if (StudioKimyaGraph::is_overlay_type(type)) {
		holder->add_child(StudioKimyaText::build_overlay(type)); // A CanvasLayer: drawn into the viewer's own viewport.
	}
	r_stack.insert(p_id);
	for (int port = 0; port < StudioKimyaGraph::get_input_count(type); port++) {
		const String from = StudioKimyaGraph::input_of(p_shot, p_id, port);
		if (Node3D *child = from.is_empty() ? nullptr : _build_node(p_shot, from, r_build, r_stack)) {
			input_parent->add_child(child);
		}
	}
	r_stack.erase(p_id);
	r_build.nodes[p_id].push_back(holder);
	return holder;
}

StudioKimyaGraph::Build StudioKimyaGraph::build(const Dictionary &p_shot) {
	Build result;
	const Array nodes = p_shot.get("nodes", Array());
	for (int i = 0; i < nodes.size(); i++) {
		const Dictionary node = nodes[i];
		if (String(node.get("type", String())) == "render") {
			HashSet<String> stack;
			result.root = _build_node(p_shot, node["id"], result, stack);
			break;
		}
	}
	if (!result.root) {
		result.problems.push_back(TTR("The shot has no Render node, so nothing is shown."));
	} else if (!result.camera) {
		result.problems.push_back(TTR("No Camera node feeds the Render node."));
	}
	return result;
}

static bool _explicit_frame(const Dictionary &p_record, const Ref<Texture2D> &p_sheet, bool p_rpg, const String &p_animation, int p_frame, const String &p_facing, Rect2 &r_region, bool &r_mirror) {
	if (p_sheet.is_null()) {
		return false;
	}
	const int columns = CLAMP(int(p_record.get(p_rpg ? "rpg_columns" : "columns", p_rpg ? 3 : 1)), 1, 64);
	const int rows = CLAMP(int(p_record.get(p_rpg ? "rpg_rows" : "rows", p_rpg ? 4 : 1)), 1, 64);
	const Variant list = p_record.get(p_rpg ? "rpg_animations" : "animations", Array());
	const Array animations = list.get_type() == Variant::ARRAY ? Array(list) : Array();
	Vector<int> cells;
	for (int i = 0; i < animations.size(); i++) {
		if (animations[i].get_type() == Variant::DICTIONARY && String(Dictionary(animations[i]).get("name", String())) == p_animation) {
			cells = StudioScene3D::animation_cells(animations[i], columns);
			break;
		}
	}
	const int cell = CLAMP(cells.is_empty() ? p_frame : cells[p_frame % cells.size()], 0, columns * rows - 1);
	const Size2 frame(p_sheet->get_width() / columns, p_sheet->get_height() / rows);
	r_region = Rect2(Vector2(cell % columns, cell / columns) * frame, frame);
	r_mirror = !p_rpg && p_facing == "left";
	return true;
}

static void _apply_character(Node3D *p_holder, const Dictionary &p_shot, const Dictionary &p_node, double p_time, double p_fps) {
	Sprite3D *sprite = Object::cast_to<Sprite3D>(p_holder->get_node_or_null(NodePath("Sprite")));
	if (!sprite) {
		return;
	}
	const Dictionary params = _params(p_node);
	const Variant record_value = StudioScene3D::load_characters().get(params.get("character_id", String()), Variant());
	if (record_value.get_type() != Variant::DICTIONARY) {
		sprite->set_texture(Ref<Texture2D>());
		return;
	}
	const Dictionary record = record_value;
	bool rpg = false;
	const Ref<Texture2D> sheet = StudioScene3D::character_sheet(record, params.get("rpg", false), rpg);
	const double pixel = MAX(double(params.get("pixel_size", 0.01)), 0.0001);
	const String billboard = params.get("billboard", "fixed_y");
	sprite->set_pixel_size(pixel);
	sprite->set_billboard_mode(billboard == "enabled" ? StandardMaterial3D::BILLBOARD_ENABLED : (billboard == "fixed_y" ? StandardMaterial3D::BILLBOARD_FIXED_Y : StandardMaterial3D::BILLBOARD_DISABLED));
	double elapsed = 0.0; // Since the keyed animation started.
	const String animation = StudioKimyaGraph::animation_at(p_node, p_time, p_fps, elapsed);
	const String facing = params.get("facing", "right");
	const int frame = int(Math::floor(double(StudioKimyaGraph::evaluate(p_shot, p_node, "frame", p_time, p_fps))));
	Rect2 region;
	bool mirror = false;
	const bool ok = frame >= 0 ? _explicit_frame(record, sheet, rpg, animation, frame, facing, region, mirror)
							   : StudioScene3D::character_frame(record, sheet, rpg, facing, params.get("moving", false), animation, real_t(elapsed), region, mirror);
	if (!ok) {
		sprite->set_texture(Ref<Texture2D>());
		return;
	}
	sprite->set_texture(sheet);
	sprite->set_region_enabled(true);
	sprite->set_region_rect(region);
	sprite->set_flip_h(mirror);
	sprite->set_position(Vector3(0, region.size.y * pixel * 0.5, 0)); // Feet at the node's origin.
}

// Keeps a light's god ray in step with its animated colour, opacity, range and angle.
static void _apply_rays(Light3D *p_light, const Dictionary &p_shot, const Dictionary &p_node, double p_time, double p_fps) {
	if (Object::cast_to<DirectionalLight3D>(p_light) || !Dictionary(p_node["params"]).get("god_ray", false).booleanize()) {
		return;
	}
	StudioGodRays::set_ray(p_light, true, CLAMP(double(StudioKimyaGraph::evaluate(p_shot, p_node, "ray_opacity", p_time, p_fps)), 0.0, 1.0));
	StudioGodRays::set_color(p_light, p_light->get_color());
	MeshInstance3D *ray = StudioGodRays::find(p_light);
	if (!ray) {
		return;
	}
	const double range = p_light->get_param(Light3D::PARAM_RANGE);
	const double angle = p_light->get_param(Light3D::PARAM_SPOT_ANGLE);
	if (!Math::is_equal_approx(double(ray->get_meta(SNAME("ray_range"), 0.0)), range) || !Math::is_equal_approx(double(ray->get_meta(SNAME("ray_angle"), 0.0)), angle)) {
		// set_ray() keeps the old shape, so the mesh is rebuilt here (unclipped; the shader fades it at surfaces).
		ray->set_meta(SNAME("ray_range"), range);
		ray->set_meta(SNAME("ray_angle"), angle);
		StudioGodRays::apply_occlusion(p_light, Vector<StudioScene3D::WalkSolid>());
	}
}

// The frame is a function of the shot time alone, so any frame can be shown on its own.
static void _apply_video(Node3D *p_holder, const Dictionary &p_shot, const Dictionary &p_node, double p_time, double p_fps) {
	StudioKimyaVideoPlane *plane = Object::cast_to<StudioKimyaVideoPlane>(p_holder->get_node_or_null(NodePath("Video")));
	if (!plane) {
		return;
	}
	const Dictionary params = _params(p_node);
	const auto number = [&](const char *p_name) {
		return double(StudioKimyaGraph::evaluate(p_shot, p_node, p_name, p_time, p_fps));
	};
	const double t = StudioKimyaGraph::quantize_time(p_time, p_fps, int(p_node.get("animate_on_n", 1)));
	const double start = number("start_time_sec");
	const bool shown = t >= start - 1e-6;
	plane->set_visible(shown);
	if (shown) {
		const double length = plane->get_length();
		const double in = MAX(0.0, number("in_offset_sec"));
		double at = in + MAX(0.0, t - start) * number("speed");
		if (length > in) {
			if (bool(params.get("loop", false))) {
				at = in + Math::fposmod(at - in, length - in);
			} else {
				at = MIN(at, MAX(in, length - 0.05)); // Hold the last frame.
			}
		}
		plane->show_time(MAX(0.0, at));
	}
	plane->set_look(number("width_m"), number("opacity"), _to_color(StudioKimyaGraph::evaluate(p_shot, p_node, "chroma_color", p_time, p_fps), Color(0, 1, 0)), number("chroma_threshold"));
}

void StudioKimyaGraph::camera_pose(const Dictionary &p_shot, const Dictionary &p_node, double p_time, double p_fps, Transform3D &r_transform, real_t &r_fov) {
	// Camera director moves, evaluated statelessly: each move that has started blends from the shot so far.
	StudioCameraDirector::Shot shot;
	shot.position = _eval_vec3(p_shot, p_node, "position", p_time, p_fps, 0, Vector3());
	shot.rotation_deg = _eval_vec3(p_shot, p_node, "rotation_deg", p_time, p_fps, 0, Vector3());
	shot.fov = double(evaluate(p_shot, p_node, "fov", p_time, p_fps));
	const double t = quantize_time(p_time, p_fps, int(p_node.get("animate_on_n", 1)));
	Array moves = _params(p_node).get("moves", Array());
	moves = moves.duplicate();
	_sort_by(moves, "start");
	for (int i = 0; i < moves.size(); i++) {
		if (moves[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary move = moves[i];
		const double start = move.get("start", 0.0);
		if (t < start) {
			continue;
		}
		const double duration = move.get("duration", 1.0);
		const double weight = duration > 0.0 ? CLAMP((t - start) / duration, 0.0, 1.0) : 1.0;
		const StudioCameraDirector::Shot target = StudioCameraDirector::shot_from_dict(move, shot);
		shot = StudioCameraDirector::interpolate(shot, target, StudioCameraDirector::apply_ease(StudioCameraDirector::ease_from_string(move.get("ease", "linear")), real_t(weight)));
	}
	r_transform = shot.get_transform();
	r_fov = CLAMP(real_t(shot.fov), real_t(1.0), real_t(179.0));
}

void StudioKimyaGraph::apply(const Dictionary &p_shot, const Build &p_build, double p_time, double p_fps) {
	for (const KeyValue<String, Vector<Node3D *>> &E : p_build.nodes) {
		const Dictionary node = find_node(p_shot, E.key);
		if (node.is_empty()) {
			continue;
		}
		const String type = node.get("type", String());
		if (type == "merge" || type == "render") {
			continue;
		}
		if (type == "image_overlay") { // Flat in the frame: no 3D transform.
			for (Node3D *holder : E.value) {
				_apply_image_overlay(holder, p_shot, node, p_time, p_fps);
			}
			continue;
		}
		const Vector3 position = _eval_vec3(p_shot, node, "position", p_time, p_fps, 0, Vector3());
		const Vector3 rotation = _eval_vec3(p_shot, node, "rotation_deg", p_time, p_fps, 0, Vector3());
		Vector3 scale = _eval_vec3(p_shot, node, "scale", p_time, p_fps, 0, Vector3(1, 1, 1));
		for (int c = 0; c < 3; c++) {
			scale[c] = Math::abs(scale[c]) < 0.0001 ? 0.0001 : scale[c]; // A zero scale can't be inverted.
		}
		Transform3D transform(_degrees_basis(rotation) * Basis::from_scale(scale), position);
		if (type == "light" || type == "camera") {
			transform.basis = _degrees_basis(rotation);
		}
		real_t fov = 40.0;
		if (type == "camera") {
			camera_pose(p_shot, node, p_time, p_fps, transform, fov);
		}
		for (Node3D *holder : E.value) {
			holder->set_transform(transform);
			if (type == "transform") {
				if (Node3D *pivot = Object::cast_to<Node3D>(holder->get_node_or_null(NodePath("Pivot")))) {
					pivot->set_position(-_eval_vec3(p_shot, node, "pivot", p_time, p_fps, 0, Vector3()));
				}
			} else if (type == "camera") {
				if (Camera3D *camera = Object::cast_to<Camera3D>(holder->get_node_or_null(NodePath("Camera")))) {
					camera->set_fov(fov);
				}
			} else if (type == "light") {
				if (Light3D *light = Object::cast_to<Light3D>(holder->get_node_or_null(NodePath("Light")))) {
					light->set_color(_to_color(evaluate(p_shot, node, "color", p_time, p_fps), Color(1, 1, 1)));
					light->set_param(Light3D::PARAM_ENERGY, MAX(0.0, double(evaluate(p_shot, node, "energy", p_time, p_fps))));
					if (!Object::cast_to<DirectionalLight3D>(light)) {
						light->set_param(Light3D::PARAM_RANGE, MAX(0.01, double(evaluate(p_shot, node, "range", p_time, p_fps))));
					}
					if (Object::cast_to<SpotLight3D>(light)) {
						light->set_param(Light3D::PARAM_SPOT_ANGLE, CLAMP(double(evaluate(p_shot, node, "spot_angle", p_time, p_fps)), 0.1, 179.0));
					}
					_apply_rays(light, p_shot, node, p_time, p_fps);
				}
			} else if (type == "character") {
				_apply_character(holder, p_shot, node, p_time, p_fps);
			} else if (type == "video_plane") {
				_apply_video(holder, p_shot, node, p_time, p_fps);
			} else if (type == "image_plane") {
				_apply_image_plane(holder, p_shot, node, p_time, p_fps);
			} else if (type == "puppet") {
				StudioKimyaPuppet::apply(holder, p_shot, node, p_time, p_fps);
			} else if (type == "text3d") {
				StudioKimyaText::apply_text3d(holder, p_shot, node, p_time, p_fps);
			} else if (is_overlay_type(type)) {
				StudioKimyaText::apply_overlay(holder, p_shot, node, p_build.nodes, p_time, p_fps);
			}
		}
	}
}

// ---------------------------------------------------------------------------------------------
// Self-check.

String StudioKimyaGraph::self_test() {
	PackedStringArray failures;
	const auto check = [&](bool p_ok, const char *p_what) {
		if (!p_ok) {
			failures.push_back(p_what);
		}
	};
	const auto close_to = [](double p_a, double p_b) { return Math::abs(p_a - p_b) < 1e-6; };

	Dictionary node = default_node("transform", "transform_1");
	set_key(node, "energy", 0.0, 0.0, "linear");
	set_key(node, "energy", 1.0, 10.0, "linear");
	const Array linear = Dictionary(node["keyframes"])["energy"];
	check(close_to(sample_curve(linear, 0.5), 5.0), "linear midpoint");
	check(close_to(sample_curve(linear, -1.0), 0.0) && close_to(sample_curve(linear, 2.0), 10.0), "hold outside the keys");
	set_key(node, "energy", 0.0, 0.0, "stepped");
	check(close_to(sample_curve(Dictionary(node["keyframes"])["energy"], 0.99), 0.0), "stepped holds");
	set_key(node, "energy", 0.0, 0.0, "smooth");
	check(close_to(sample_curve(Dictionary(node["keyframes"])["energy"], 0.5), 5.0), "smooth midpoint");
	set_key(node, "energy", 0.5, 2.0);
	check(Array(Dictionary(node["keyframes"])["energy"]).size() == 3 && close_to(_key_time(Array(Dictionary(node["keyframes"])["energy"])[1]), 0.5), "keys stay sorted");
	set_key(node, "position", 0.0, _vec(0, 0, 0), "linear");
	set_key(node, "position", 2.0, _vec(2, 4, 6));
	check(_to_vec3(sample_curve(Dictionary(node["keyframes"])["position"], 1.0), Vector3()).is_equal_approx(Vector3(1, 2, 3)), "vector keys");

	check(close_to(quantize_time(0.54, 24, 2), 0.5), "on twos at 24 fps");
	check(close_to(quantize_time(5.0 / 24.0, 24, 1), 5.0 / 24.0), "on ones keeps the time");
	check(close_to(quantize_time(6.0 / 24.0, 24, 3), 6.0 / 24.0), "an exact step stays put");

	check(noise(3, 1.37, 1) == noise(3, 1.37, 1) && noise(3, 1.37, 1) != noise(4, 1.37, 1), "noise is seeded and repeatable");
	bool in_range = true;
	for (int i = 0; i < 200; i++) {
		in_range = in_range && Math::abs(noise(7, i * 0.173, i % 3)) <= 1.0;
	}
	check(in_range, "noise stays in -1..1");

	HashMap<String, double> vars;
	vars["t"] = 2.0;
	vars["value"] = 1.5;
	double result = 0;
	String error;
	check(evaluate_expression("2 + 3 * 4", vars, result, error) && close_to(result, 14.0), "precedence");
	check(evaluate_expression("-2^2", vars, result, error) && close_to(result, -4.0), "power before minus");
	check(evaluate_expression("max(1, t) ^ 2 + sin(0) + value", vars, result, error) && close_to(result, 5.5), "functions and variables");
	check(evaluate_expression("clamp(t * 10, 0, 5)", vars, result, error) && close_to(result, 5.0), "clamp");
	check(!evaluate_expression("OS.get_name()", vars, result, error), "no engine access");
	check(!evaluate_expression("1 +", vars, result, error) && !evaluate_expression("1 / 0", vars, result, error), "errors");

	// Handles left where the curve puts them change nothing; a dragged one bends the curve and mirrors.
	Dictionary curved = default_node("transform", "transform_1");
	set_key(curved, "energy", 0.0, 0.0, "smooth");
	set_key(curved, "energy", 1.0, 3.0, "smooth");
	set_key(curved, "energy", 2.0, 4.0, "smooth");
	Array bent = Dictionary(curved["keyframes"])["energy"];
	const double plain = sample_curve(bent, 0.4);
	double dt = 0.0;
	double dv = 0.0;
	check(get_handle(bent, 1, 0, true, dt, dv), "a middle key has an out handle");
	set_handle(bent, 1, 0, true, dt, dv, false);
	check(Math::abs(double(sample_curve(bent, 0.4)) - plain) < 1e-4, "default handles keep the shape");
	set_handle(bent, 1, 0, true, 0.25, 1.0, false);
	double in_dt = 0.0;
	double in_dv = 0.0;
	get_handle(bent, 1, 0, false, in_dt, in_dv);
	check(close_to(in_dv / in_dt, 4.0), "aligned handles share a slope");
	check(close_to(sample_curve(bent, 1.0), 3.0), "keys stay on a bent curve");

	Dictionary shot = default_shot("test", "Test");
	Array nodes = shot["nodes"];
	nodes.push_back(default_node("transform", "transform_1"));
	check(connect_nodes(shot, "merge_1", "transform_1", 0), "connect");
	check(!connect_nodes(shot, "transform_1", "merge_1", 2), "a loop is refused");
	check(!connect_nodes(shot, "render_1", "merge_1", 3), "render has no output");
	check(input_of(shot, "render_1", 0) == "merge_1", "input_of");

	Dictionary shaky = default_node("asset", "asset_1");
	Array modifiers;
	Dictionary expression = default_modifier("expression", "position");
	expression["expression"] = "value + t";
	expression["component"] = 1;
	modifiers.push_back(expression);
	shaky["modifiers"] = modifiers;
	shaky["animate_on_n"] = 2;
	check(_to_vec3(evaluate(shot, shaky, "position", 0.54, 24), Vector3()).is_equal_approx(Vector3(0, 0.5, 0)), "modifiers use the quantized time");

	Dictionary actor = default_node("character", "character_1");
	set_key(actor, ANIMATION_PARAM, 1.0, "walk");
	set_key(actor, ANIMATION_PARAM, 2.0, "attack");
	double elapsed = 0.0;
	check(animation_at(actor, 0.5, 24, elapsed) == "idle" && close_to(elapsed, 0.5), "the parameter plays before the first animation key");
	check(animation_at(actor, 2.5, 24, elapsed) == "attack" && close_to(elapsed, 0.5), "frames restart at an animation key");
	Dictionary second_key = Array(Dictionary(actor["keyframes"])[ANIMATION_PARAM])[1];
	second_key["restart_frame"] = false;
	check(animation_at(actor, 2.5, 24, elapsed) == "attack" && close_to(elapsed, 1.5), "without a restart the frames run on");

	// ImagePlane and ImageOverlay defaults and keyable parameters.
	{
		const Dictionary plane = default_node("image_plane", "image_plane_1");
		const Dictionary plane_params = plane["params"];
		check(String(plane_params.get("pivot", "")) == "center" && String(plane_params.get("billboard_mode", "")) == "disabled" && bool(plane_params.get("double_sided", false)) && bool(plane_params.get("shaded", false)), "image plane defaults");
		check(String(plane_params.get("alpha_cut", "")) == "blend" && !bool(plane_params.get("filter_nearest", true)) && close_to(double(plane_params.get("emission_energy", 1.0)), 0.0), "image plane material defaults");
		check(is_animatable_param("opacity", plane_params["opacity"]) && is_animatable_param("tint", plane_params["tint"]) && is_animatable_param("emission_color", plane_params["emission_color"]) && is_animatable_param("emission_energy", plane_params["emission_energy"]), "image plane keyable parameters");
		check(!is_animatable_param("texture_path", plane_params["texture_path"]) && !is_animatable_param("flip_h", plane_params["flip_h"]), "image plane structural parameters");
		const Dictionary overlay = default_node("image_overlay", "image_overlay_1");
		const Dictionary overlay_params = overlay["params"];
		check(String(overlay_params.get("fit_mode", "")) == "contain" && Array(overlay_params["scale"]).size() == 2 && is_overlay_type("image_overlay") && !overlay_params.has("position"), "image overlay defaults");
		check(get_input_count("image_plane") == 0 && has_output("image_overlay"), "image nodes are sources");
	}

	const String text_failures = StudioKimyaText::self_test();
	if (!text_failures.is_empty()) {
		failures.push_back(text_failures);
	}
	return String(", ").join(failures);
}
