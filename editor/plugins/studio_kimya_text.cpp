/**************************************************************************/
/*  studio_kimya_text.cpp                                                 */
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

#include "studio_kimya_text.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/math/basis.h"
#include "core/math/math_funcs.h"
#include "editor/plugins/studio_balloons.h"
#include "editor/plugins/studio_dialogue_boxes.h"
#include "editor/plugins/studio_kimya_graph.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/node_3d.h"
#include "scene/gui/box_container.h"
#include "scene/gui/label.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/texture_rect.h"
#include "scene/main/canvas_layer.h"
#include "scene/main/viewport.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "scene/resources/atlas_texture.h"
#include "scene/resources/curve.h"
#include "scene/resources/material.h"
#include "scene/theme/theme_db.h"

static bool _is_number(const Variant &p_value) {
	return p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT;
}

static double _num(const Variant &p_value, double p_default) {
	return _is_number(p_value) ? double(p_value) : p_default;
}

static Vector3 _vec3(const Variant &p_value, const Vector3 &p_default) {
	if (p_value.get_type() != Variant::ARRAY) {
		return p_default;
	}
	const Array a = p_value;
	return (a.size() >= 3 && _is_number(a[0]) && _is_number(a[1]) && _is_number(a[2])) ? Vector3(a[0], a[1], a[2]) : p_default;
}

static Vector2 _vec2(const Variant &p_value, const Vector2 &p_default) {
	if (p_value.get_type() != Variant::ARRAY) {
		return p_default;
	}
	const Array a = p_value;
	return (a.size() >= 2 && _is_number(a[0]) && _is_number(a[1])) ? Vector2(a[0], a[1]) : p_default;
}

static Color _color(const Variant &p_value, const Color &p_default) {
	if (p_value.get_type() == Variant::STRING) {
		return Color::from_string(p_value, p_default);
	}
	if (p_value.get_type() != Variant::ARRAY || Array(p_value).size() < 3) {
		return p_default;
	}
	const Array a = p_value;
	return Color(_num(a[0], 1), _num(a[1], 1), _num(a[2], 1), a.size() > 3 ? _num(a[3], 1) : 1.0);
}

static Basis _degrees_basis(const Vector3 &p_degrees) {
	return Basis::from_euler(Vector3(Math::deg_to_rad(p_degrees.x), Math::deg_to_rad(p_degrees.y), Math::deg_to_rad(p_degrees.z)));
}

static Dictionary _params(const Dictionary &p_node) {
	const Variant params = p_node.get("params", Variant());
	return params.get_type() == Variant::DICTIONARY ? Dictionary(params) : Dictionary();
}

static Variant _eval(const Dictionary &p_shot, const Dictionary &p_node, const String &p_param, double p_time, double p_fps) {
	return StudioKimyaGraph::evaluate(p_shot, p_node, p_param, p_time, p_fps);
}

PackedStringArray StudioKimyaText::list_fonts() {
	PackedStringArray fonts;
	if (!DirAccess::dir_exists_absolute(FONTS_DIR)) {
		return fonts;
	}
	PackedStringArray files = DirAccess::get_files_at(FONTS_DIR);
	files.sort();
	for (const String &file : files) {
		const String extension = file.get_extension().to_lower();
		if (extension == "ttf" || extension == "otf" || extension == "woff" || extension == "woff2" || extension == "fnt" || extension == "tres") {
			fonts.push_back(String(FONTS_DIR).path_join(file));
		}
	}
	return fonts;
}

Ref<Font> StudioKimyaText::load_font(const String &p_path) {
	if (!p_path.is_empty() && ResourceLoader::exists(p_path)) {
		const Ref<Font> font = ResourceLoader::load(p_path);
		if (font.is_valid()) {
			return font;
		}
	}
	return ThemeDB::get_singleton()->get_fallback_font();
}

// ---------------------------------------------------------------------------------------------
// Lyrics and subtitles.

static void _sort_cues(Array &r_cues) {
	for (int i = 1; i < r_cues.size(); i++) {
		const Variant moving = r_cues[i];
		const double start = Dictionary(moving)["start"];
		int j = i - 1;
		while (j >= 0 && double(Dictionary(r_cues[j])["start"]) > start) {
			r_cues[j + 1] = r_cues[j];
			j--;
		}
		r_cues[j + 1] = moving;
	}
}

static Dictionary _cue(double p_start, double p_end, const String &p_text) {
	Dictionary cue;
	cue["start"] = p_start;
	cue["end"] = MAX(p_end, p_start);
	cue["text"] = p_text;
	return cue;
}

// "HH:MM:SS,mmm", "MM:SS.xx" or "SS.x" in seconds; -1 when it isn't a time.
static double _parse_time(const String &p_text) {
	const PackedStringArray parts = p_text.strip_edges().replace(",", ".").split(":");
	if (parts.is_empty() || parts.size() > 3) {
		return -1;
	}
	double seconds = 0;
	for (const String &part : parts) {
		if (!part.is_valid_float() || part.contains("-")) {
			return -1;
		}
		seconds = seconds * 60 + part.to_float();
	}
	return seconds;
}

Array StudioKimyaText::parse_srt(const String &p_text) {
	Array cues;
	const PackedStringArray lines = p_text.replace("\r", "").split("\n");
	int i = 0;
	while (i < lines.size()) {
		const String line = lines[i].strip_edges();
		if (!line.contains("-->")) {
			i++;
			continue;
		}
		const double start = _parse_time(line.get_slice("-->", 0));
		String end_text = line.get_slice("-->", 1).strip_edges();
		end_text = end_text.get_slicec(' ', 0); // Drops "X1:..." position hints.
		const double end = _parse_time(end_text);
		i++;
		PackedStringArray text;
		while (i < lines.size() && !lines[i].strip_edges().is_empty()) {
			text.push_back(lines[i].strip_edges());
			i++;
		}
		if (start >= 0 && end >= 0) {
			cues.push_back(_cue(start, end, String("\n").join(text)));
		}
	}
	_sort_cues(cues);
	return cues;
}

Array StudioKimyaText::parse_lrc(const String &p_text, double p_last_duration) {
	// shortcut: the [offset:] tag and <word> timings are ignored; add them when karaoke-style lyrics are needed.
	Array entries; // [{start, text}], an empty text ends the cue before it.
	const PackedStringArray lines = p_text.replace("\r", "").split("\n");
	for (const String &raw : lines) {
		String line = raw.strip_edges();
		PackedFloat64Array times;
		while (line.begins_with("[") && line.contains("]")) {
			const String tag = line.substr(1, line.find("]") - 1);
			line = line.substr(line.find("]") + 1);
			const double time = _parse_time(tag);
			if (time >= 0 && tag.contains(":")) {
				times.push_back(time);
			}
		}
		for (int t = 0; t < times.size(); t++) {
			Dictionary entry;
			entry["start"] = times[t];
			entry["text"] = line.strip_edges();
			entries.push_back(entry);
		}
	}
	_sort_cues(entries);
	Array cues;
	for (int i = 0; i < entries.size(); i++) {
		const Dictionary entry = entries[i];
		const String text = entry["text"];
		if (text.is_empty()) {
			continue;
		}
		const double start = entry["start"];
		const double end = i + 1 < entries.size() ? double(Dictionary(entries[i + 1])["start"]) : start + p_last_duration;
		cues.push_back(_cue(start, end, text));
	}
	return cues;
}

Array StudioKimyaText::read_lyrics(const String &p_path, String &r_error) {
	r_error = String();
	if (!FileAccess::exists(p_path)) {
		r_error = vformat(TTR("%s doesn't exist."), p_path);
		return Array();
	}
	const String text = FileAccess::get_file_as_string(p_path);
	const String extension = p_path.get_extension().to_lower();
	const Array cues = extension == "lrc" ? parse_lrc(text) : parse_srt(text);
	if (cues.is_empty()) {
		r_error = vformat(TTR("No timed lines found in %s (expected .srt or .lrc)."), p_path.get_file());
	}
	return cues;
}

Dictionary StudioKimyaText::cue_at(const Array &p_cues, double p_time) {
	Dictionary found;
	for (int i = 0; i < p_cues.size(); i++) {
		if (p_cues[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary cue = p_cues[i];
		if (p_time + 1e-6 >= _num(cue.get("start", 0.0), 0.0) && p_time < _num(cue.get("end", 0.0), 0.0)) {
			found = cue; // The latest-starting cue wins where cues overlap.
		}
	}
	return found;
}

void StudioKimyaText::add_typewriter_keys(Dictionary &r_node, const Array &p_cues) {
	Dictionary keyframes = r_node.get("keyframes", Dictionary());
	keyframes.erase("typewriter");
	r_node["keyframes"] = keyframes;
	for (int i = 0; i < p_cues.size(); i++) {
		const Dictionary cue = p_cues[i];
		const double start = cue["start"];
		const double rise = MIN(1.0, (double(cue["end"]) - start) * 0.5);
		StudioKimyaGraph::set_key(r_node, "typewriter", start, 0.0, "linear");
		StudioKimyaGraph::set_key(r_node, "typewriter", start + MAX(rise, 0.01), 1.0, "stepped"); // Held until the next cue.
	}
}

// ---------------------------------------------------------------------------------------------
// Follower.

Vector<double> StudioKimyaText::follower_ranks(int p_count, const String &p_order, int p_seed) {
	Vector<double> ranks;
	ranks.resize(MAX(p_count, 0));
	if (p_order == "random") {
		Vector<int> order;
		for (int i = 0; i < p_count; i++) {
			order.push_back(i);
		}
		uint32_t state = uint32_t(p_seed) * 2654435761u + 1u;
		for (int i = p_count - 1; i > 0; i--) {
			state ^= state << 13;
			state ^= state >> 17;
			state ^= state << 5;
			const int j = int(state % uint32_t(i + 1));
			const int swap = order[i];
			order.write[i] = order[j];
			order.write[j] = swap;
		}
		for (int i = 0; i < p_count; i++) {
			ranks.write[order[i]] = i;
		}
		return ranks;
	}
	const double center = (p_count - 1) * 0.5;
	for (int i = 0; i < p_count; i++) {
		if (p_order == "right_to_left") {
			ranks.write[i] = p_count - 1 - i;
		} else if (p_order == "center_out") {
			ranks.write[i] = Math::floor(Math::abs(i - center)); // The middle one (or two) first.
		} else {
			ranks.write[i] = i;
		}
	}
	return ranks;
}

// ---------------------------------------------------------------------------------------------
// Text3D.

static String _shown_text(const Dictionary &p_params, double p_time) {
	const Variant cues = p_params.get("cues", Variant());
	if (cues.get_type() == Variant::ARRAY && !Array(cues).is_empty()) {
		return StudioKimyaText::cue_at(cues, p_time).get("text", String());
	}
	return p_params.get("text", String());
}

static void _clear_children(Node *p_node) {
	for (int i = p_node->get_child_count() - 1; i >= 0; i--) {
		Node *child = p_node->get_child(i);
		p_node->remove_child(child);
		child->queue_free();
	}
}

// One MeshInstance3D per visible character, each centred on its own cell (so it turns about its middle), with
// its line offset (metres along the line) and line baseline kept as metadata for the per-frame placement.
static void _layout_glyphs(Node3D *p_glyphs, const Dictionary &p_params, const String &p_text, double p_font_size, double p_depth, double p_line_spacing) {
	_clear_children(p_glyphs);
	const Ref<Font> font = StudioKimyaText::load_font(p_params.get("font", String()));
	if (font.is_null()) {
		return;
	}
	const int size = CLAMP(int(Math::round(p_font_size)), 4, 1024);
	const double pixel = CLAMP(_num(p_params.get("pixel_size", 0.01), 0.01), 0.0001, 1.0);
	const String style = p_params.get("text_style", "extruded");
	const String alignment = p_params.get("alignment", "center");
	const double line_height = font->get_height(size) * MAX(p_line_spacing, 0.1) * pixel;
	const PackedStringArray lines = p_text.split("\n");
	int index = 0;
	for (int l = 0; l < lines.size(); l++) {
		const String line = lines[l];
		// shortcut: advances come from get_char_size, without kerning pairs; fine for display text, switch to a
		// TextServer shaped line if a script font needs ligatures.
		Vector<double> advances;
		double width = 0;
		for (int c = 0; c < line.length(); c++) {
			const double advance = font->get_char_size(line[c], size).x * pixel;
			advances.push_back(advance);
			width += advance;
		}
		const double start = alignment == "left" ? 0.0 : (alignment == "right" ? -width : -width * 0.5);
		const double baseline = -(l - (lines.size() - 1) * 0.5) * line_height; // Lines centred on the node.
		double x = start;
		for (int c = 0; c < line.length(); c++) {
			const char32_t character = line[c];
			const double middle = x + advances[c] * 0.5;
			x += advances[c];
			if (character == ' ' || character == '\t') {
				continue;
			}
			Ref<TextMesh> mesh;
			mesh.instantiate();
			mesh->set_text(String::chr(character));
			mesh->set_font(font);
			mesh->set_font_size(size);
			mesh->set_pixel_size(pixel);
			mesh->set_depth(style == "flat" ? 0.0 : MAX(p_depth, 0.0));
			mesh->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
			mesh->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
			MeshInstance3D *glyph = memnew(MeshInstance3D);
			glyph->set_name("Glyph" + itos(index));
			glyph->set_mesh(mesh);
			Ref<StandardMaterial3D> material;
			material.instantiate();
			material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
			material->set_cull_mode(BaseMaterial3D::CULL_DISABLED); // Flat cards read from both sides.
			glyph->set_material_override(material);
			glyph->set_meta("kimya_x", middle);
			glyph->set_meta("kimya_y", baseline);
			p_glyphs->add_child(glyph);
			index++;
		}
	}
}

void StudioKimyaText::apply_text3d(Node3D *p_holder, const Dictionary &p_shot, const Dictionary &p_node, double p_time, double p_fps) {
	Node3D *glyphs = Object::cast_to<Node3D>(p_holder->get_node_or_null(NodePath("Glyphs")));
	if (!glyphs) {
		return;
	}
	const Dictionary params = _params(p_node);
	const double t = StudioKimyaGraph::quantize_time(p_time, p_fps, int(p_node.get("animate_on_n", 1)));
	const String text = _shown_text(params, t);
	const double font_size = _num(_eval(p_shot, p_node, "font_size", p_time, p_fps), 64);
	const double depth = _num(_eval(p_shot, p_node, "depth", p_time, p_fps), 0.05);
	const double line_spacing = _num(_eval(p_shot, p_node, "line_spacing", p_time, p_fps), 1.0);
	const String layout = vformat("%s|%s|%d|%.4f|%.3f|%s|%s|%s", text, String(params.get("font", "")), int(Math::round(font_size)), depth, line_spacing,
			String(params.get("text_style", "")), String(params.get("alignment", "")), String::num(_num(params.get("pixel_size", 0.01), 0.01)));
	if (String(glyphs->get_meta("kimya_layout", String())) != layout) {
		_layout_glyphs(glyphs, params, text, font_size, depth, line_spacing);
		glyphs->set_meta("kimya_layout", layout);
	}

	const int count = glyphs->get_child_count();
	const double typewriter = CLAMP(_num(_eval(p_shot, p_node, "typewriter", p_time, p_fps), 1.0), 0.0, 1.0);
	const int shown = int(Math::floor(typewriter * count + 1e-6));
	const Color color = _color(_eval(p_shot, p_node, "color", p_time, p_fps), Color(1, 1, 1));
	const Color emission_color = _color(_eval(p_shot, p_node, "emission_color", p_time, p_fps), color);
	const double emission = MAX(0.0, _num(_eval(p_shot, p_node, "emission", p_time, p_fps), 0.0));

	// Follower: the first enabled one delays each glyph's glyph_* channels by its rank.
	Vector<double> ranks;
	double delay = 0;
	const Array modifiers = p_node.get("modifiers", Array());
	for (int m = 0; m < modifiers.size(); m++) {
		const Dictionary modifier = modifiers[m];
		if (String(modifier.get("type", "")) == "follower" && bool(modifier.get("enabled", true))) {
			ranks = follower_ranks(count, modifier.get("order", "left_to_right"), int(_num(modifier.get("seed", 1), 1)));
			delay = _num(modifier.get("delay_sec", 0.05), 0.05);
			break;
		}
	}

	// Text on a path: glyphs ride a Curve3D through path_points, path_offset metres along it.
	Ref<Curve3D> curve;
	double path_offset = 0;
	const Variant points = params.get("path_points", Variant());
	if (bool(params.get("path_enabled", false)) && points.get_type() == Variant::ARRAY && Array(points).size() >= 2) {
		curve.instantiate();
		const Array list = points;
		for (int i = 0; i < list.size(); i++) {
			curve->add_point(_vec3(list[i], Vector3()));
		}
		path_offset = _num(_eval(p_shot, p_node, "path_offset", p_time, p_fps), 0.0);
	}

	for (int i = 0; i < count; i++) {
		MeshInstance3D *glyph = Object::cast_to<MeshInstance3D>(glyphs->get_child(i));
		if (!glyph) {
			continue;
		}
		const double glyph_time = p_time - (ranks.is_empty() ? 0.0 : ranks[i] * delay);
		const Vector3 offset = _vec3(_eval(p_shot, p_node, "glyph_offset", glyph_time, p_fps), Vector3());
		const Vector3 rotation = _vec3(_eval(p_shot, p_node, "glyph_rotation_deg", glyph_time, p_fps), Vector3());
		Vector3 scale = _vec3(_eval(p_shot, p_node, "glyph_scale", glyph_time, p_fps), Vector3(1, 1, 1));
		for (int c = 0; c < 3; c++) {
			scale[c] = Math::abs(scale[c]) < 0.0001 ? 0.0001 : scale[c];
		}
		const double opacity = CLAMP(_num(_eval(p_shot, p_node, "glyph_opacity", glyph_time, p_fps), 1.0), 0.0, 1.0);

		const double x = glyph->get_meta("kimya_x", 0.0);
		const double y = glyph->get_meta("kimya_y", 0.0);
		Transform3D place(Basis(), Vector3(x, y, 0));
		if (curve.is_valid() && curve->get_baked_length() > 0) {
			const real_t length = curve->get_baked_length();
			const real_t d = CLAMP(real_t(x + path_offset), real_t(0), length);
			const Vector3 point = curve->sample_baked(d, true);
			const real_t ahead = MIN(d + real_t(0.01), length);
			Vector3 tangent = ahead > d ? curve->sample_baked(ahead, true) - point : point - curve->sample_baked(MAX(d - real_t(0.01), real_t(0)), true);
			tangent = tangent.length() > 1e-6 ? tangent.normalized() : Vector3(1, 0, 0);
			Vector3 normal = tangent.cross(Vector3(0, 1, 0));
			if (normal.length() < 1e-4) {
				normal = Vector3(0, 0, 1);
			}
			normal.normalize();
			const Vector3 up = normal.cross(tangent).normalized();
			place = Transform3D(Basis(tangent, up, normal), point + up * y);
		}
		glyph->set_transform(place * Transform3D(_degrees_basis(rotation) * Basis::from_scale(scale), offset));
		glyph->set_visible(i < shown && opacity > 0.001);
		const Ref<StandardMaterial3D> material = glyph->get_material_override();
		if (material.is_valid()) {
			material->set_albedo(Color(color.r, color.g, color.b, color.a * opacity));
			material->set_feature(BaseMaterial3D::FEATURE_EMISSION, emission > 0.0);
			material->set_emission(emission_color);
			material->set_emission_energy_multiplier(emission);
		}
	}
}

// ---------------------------------------------------------------------------------------------
// Overlays.

static Control *_full_rect_root(CanvasLayer *p_layer) {
	Control *root = memnew(Control);
	root->set_name("Root");
	root->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	p_layer->add_child(root);
	return root;
}

Node *StudioKimyaText::build_overlay(const String &p_type) {
	CanvasLayer *layer = memnew(CanvasLayer);
	layer->set_name("Overlay");
	layer->set_layer(p_type == "subtitle" ? 3 : (p_type == "dialogue_box" ? 2 : 1)); // Subtitles over boxes over balloons.
	Control *root = _full_rect_root(layer);
	if (p_type == "dialogue_box") {
		PanelContainer *box = memnew(PanelContainer);
		box->set_name("Box");
		box->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
		root->add_child(box);
		HBoxContainer *row = memnew(HBoxContainer);
		row->set_name("Row");
		box->add_child(row);
		TextureRect *portrait = memnew(TextureRect);
		portrait->set_name("Portrait");
		portrait->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
		portrait->set_stretch_mode(TextureRect::STRETCH_KEEP_ASPECT_CENTERED);
		row->add_child(portrait);
		VBoxContainer *column = memnew(VBoxContainer);
		column->set_name("Column");
		column->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		row->add_child(column);
		Label *speaker = memnew(Label);
		speaker->set_name("Speaker");
		column->add_child(speaker);
		Label *text = memnew(Label);
		text->set_name("Text");
		text->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
		text->set_v_size_flags(Control::SIZE_EXPAND_FILL);
		column->add_child(text);
	} else if (p_type == "balloon") {
		TextureRect *balloon = memnew(TextureRect);
		balloon->set_name("Balloon");
		balloon->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
		balloon->set_stretch_mode(TextureRect::STRETCH_SCALE);
		balloon->set_texture_filter(CanvasItem::TEXTURE_FILTER_NEAREST);
		root->add_child(balloon);
	} else {
		Label *line = memnew(Label);
		line->set_name("Line");
		line->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
		line->set_vertical_alignment(VERTICAL_ALIGNMENT_BOTTOM);
		line->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
		root->add_child(line);
	}
	return layer;
}

static void _set_label_font(Label *p_label, const Dictionary &p_params, double p_size) {
	const String font_path = p_params.get("font", String());
	if (!font_path.is_empty()) {
		const Ref<Font> font = StudioKimyaText::load_font(font_path);
		if (font.is_valid()) {
			p_label->add_theme_font_override("font", font);
		}
	} else if (p_label->has_theme_font_override("font")) {
		p_label->remove_theme_font_override("font");
	}
	p_label->add_theme_font_size_override("font_size", MAX(1, int(Math::round(p_size))));
}

static void _apply_dialogue_box(Control *p_root, const Dictionary &p_shot, const Dictionary &p_node, double p_time, double p_fps, const Size2 &p_size, double p_scale) {
	PanelContainer *box = Object::cast_to<PanelContainer>(p_root->get_node_or_null(NodePath("Box")));
	TextureRect *portrait = Object::cast_to<TextureRect>(p_root->get_node_or_null(NodePath("Box/Row/Portrait")));
	Label *speaker = Object::cast_to<Label>(p_root->get_node_or_null(NodePath("Box/Row/Column/Speaker")));
	Label *text = Object::cast_to<Label>(p_root->get_node_or_null(NodePath("Box/Row/Column/Text")));
	if (!box || !portrait || !speaker || !text) {
		return;
	}
	const Dictionary params = _params(p_node);
	// The style only changes with its ID or the frame size, so it isn't rebuilt every frame.
	const String style_id = params.get("style", StudioDialogueBoxes::DEFAULT_ID);
	const String style_key = vformat("%s|%.3f", style_id, p_scale);
	if (String(box->get_meta("kimya_style", String())) != style_key) {
		box->add_theme_style_override("panel", StudioDialogueBoxes::style_for(style_id, StudioDialogueBoxes::make_editor_default_style(), real_t(p_scale)));
		box->set_meta("kimya_style", style_key);
	}
	const double margin = _num(params.get("margin", 40), 40) * p_scale;
	const double height = _num(_eval(p_shot, p_node, "box_height", p_time, p_fps), 260) * p_scale;
	const bool top = String(params.get("box_position", "bottom")) == "top";
	box->set_position(Vector2(margin, top ? margin : p_size.y - margin - height));
	box->set_size(Vector2(MAX(p_size.x - margin * 2, 1.0), MAX(height, 1.0)));

	const String portrait_path = params.get("portrait", String());
	if (String(portrait->get_meta("kimya_path", String())) != portrait_path) {
		portrait->set_texture(!portrait_path.is_empty() && ResourceLoader::exists(portrait_path) ? Ref<Texture2D>(ResourceLoader::load(portrait_path)) : Ref<Texture2D>());
		portrait->set_meta("kimya_path", portrait_path);
	}
	portrait->set_visible(portrait->get_texture().is_valid());
	portrait->set_custom_minimum_size(Size2(height * 0.8, height * 0.8));

	const double font_size = _num(_eval(p_shot, p_node, "font_size", p_time, p_fps), 36) * p_scale;
	const Color color = _color(_eval(p_shot, p_node, "color", p_time, p_fps), Color(1, 1, 1));
	speaker->set_text(params.get("speaker", String()));
	speaker->set_visible(!speaker->get_text().is_empty());
	_set_label_font(speaker, params, font_size * 0.85);
	speaker->add_theme_color_override("font_color", color.lerp(Color(1, 0.85, 0.4), 0.5));
	text->set_text(params.get("text", String()));
	_set_label_font(text, params, font_size);
	text->add_theme_color_override("font_color", color);
	text->set_visible_ratio(CLAMP(_num(_eval(p_shot, p_node, "typewriter", p_time, p_fps), 1.0), 0.0, 1.0));
}

static void _apply_balloon(Control *p_root, Node3D *p_holder, const Dictionary &p_shot, const Dictionary &p_node, const HashMap<String, Vector<Node3D *>> &p_nodes, double p_time, double p_fps, const Size2 &p_size, double p_scale) {
	TextureRect *rect = Object::cast_to<TextureRect>(p_root->get_node_or_null(NodePath("Balloon")));
	if (!rect) {
		return;
	}
	const Dictionary params = _params(p_node);
	const Dictionary balloon = StudioBalloons::find(params.get("balloon_id", String()));
	const double t = StudioKimyaGraph::quantize_time(p_time, p_fps, int(p_node.get("animate_on_n", 1)));
	const double local = t - _num(params.get("start", 0.0), 0.0);
	if (balloon.is_empty() || local < 0 || local > StudioBalloons::duration(balloon)) {
		rect->set_visible(false);
		return;
	}
	const String balloon_id = params.get("balloon_id", String());
	Ref<AtlasTexture> atlas = rect->get_texture();
	if (atlas.is_null() || String(rect->get_meta("kimya_balloon", String())) != balloon_id) {
		atlas.instantiate();
		atlas->set_atlas(StudioBalloons::texture(balloon));
		rect->set_texture(atlas);
		rect->set_meta("kimya_balloon", balloon_id);
	}
	const Rect2 region = StudioBalloons::frame_region(balloon, atlas->get_atlas(), real_t(local));
	if (atlas->get_atlas().is_null() || region.size == Size2()) {
		rect->set_visible(false);
		return;
	}
	atlas->set_region(region);

	Vector2 head = _vec2(_eval(p_shot, p_node, "screen_position", p_time, p_fps), Vector2(0.5, 0.4)) * p_size;
	if (String(params.get("balloon_mode", "screen")) == "target") {
		const String target = params.get("target", String());
		const Viewport *viewport = p_holder->get_viewport();
		const Camera3D *camera = viewport ? viewport->get_camera_3d() : nullptr;
		if (!p_nodes.has(target) || p_nodes[target].is_empty() || !camera) {
			rect->set_visible(false);
			return;
		}
		const Node3D *target_node = p_nodes[target][0];
		const Vector3 top = target_node->get_global_transform().origin + Vector3(0, StudioBalloons::character_height(target_node), 0);
		if (camera->is_position_behind(top)) {
			rect->set_visible(false);
			return;
		}
		head = camera->unproject_position(top) - p_root->get_position(); // Relative to the frame.
	}
	const Rect2 placed = StudioBalloons::rect_2d(balloon, region, head, real_t(p_scale));
	rect->set_position(placed.position);
	rect->set_size(placed.size);
	rect->set_visible(true);
}

static void _apply_subtitle(Control *p_root, const Dictionary &p_shot, const Dictionary &p_node, double p_time, double p_fps, const Size2 &p_size, double p_scale) {
	Label *line = Object::cast_to<Label>(p_root->get_node_or_null(NodePath("Line")));
	if (!line) {
		return;
	}
	const Dictionary params = _params(p_node);
	const double t = StudioKimyaGraph::quantize_time(p_time, p_fps, int(p_node.get("animate_on_n", 1)));
	line->set_text(_shown_text(params, t));
	_set_label_font(line, params, _num(_eval(p_shot, p_node, "font_size", p_time, p_fps), 42) * p_scale);
	line->add_theme_color_override("font_color", _color(_eval(p_shot, p_node, "color", p_time, p_fps), Color(1, 1, 1)));
	line->add_theme_constant_override("outline_size", int(Math::round(MAX(0.0, _num(params.get("outline_size", 6), 6)) * p_scale)));
	line->add_theme_color_override("font_outline_color", _color(params.get("outline_color", Variant()), Color(0, 0, 0)));
	const bool shadow = params.get("shadow", true);
	const Vector2 shadow_offset = _vec2(params.get("shadow_offset", Variant()), Vector2(2, 2)) * p_scale;
	line->add_theme_color_override("font_shadow_color", shadow ? _color(params.get("shadow_color", Variant()), Color(0, 0, 0, 0.6)) : Color(0, 0, 0, 0));
	line->add_theme_constant_override("shadow_offset_x", int(Math::round(shadow_offset.x)));
	line->add_theme_constant_override("shadow_offset_y", int(Math::round(shadow_offset.y)));
	const double bottom = _num(_eval(p_shot, p_node, "bottom_margin", p_time, p_fps), 60) * p_scale;
	line->set_position(Vector2(p_size.x * 0.05, 0));
	line->set_size(Vector2(p_size.x * 0.9, MAX(p_size.y - bottom, 1.0)));
}

void StudioKimyaText::apply_overlay(Node3D *p_holder, const Dictionary &p_shot, const Dictionary &p_node, const HashMap<String, Vector<Node3D *>> &p_nodes, double p_time, double p_fps) {
	Control *root = Object::cast_to<Control>(p_holder->get_node_or_null(NodePath("Overlay/Root")));
	const Viewport *viewport = p_holder->get_viewport();
	if (!root || !viewport) {
		return;
	}
	// A viewer wider or taller than the output marks the output's rectangle ("kimya_frame"); a render doesn't.
	Rect2 frame(Point2(), viewport->get_visible_rect().size);
	if (viewport->has_meta("kimya_frame")) {
		const Rect2 marked = viewport->get_meta("kimya_frame");
		frame = marked;
		root->set_clip_contents(true); // Cut where the render would cut.
	}
	const Size2 size = frame.size;
	const double scale = MAX(size.y, 1.0f) / DESIGN_HEIGHT;
	root->set_position(frame.position);
	root->set_size(size);
	root->set_modulate(Color(1, 1, 1, CLAMP(_num(_eval(p_shot, p_node, "opacity", p_time, p_fps), 1.0), 0.0, 1.0)));
	const String type = p_node.get("type", String());
	if (type == "dialogue_box") {
		_apply_dialogue_box(root, p_shot, p_node, p_time, p_fps, size, scale);
	} else if (type == "balloon") {
		_apply_balloon(root, p_holder, p_shot, p_node, p_nodes, p_time, p_fps, size, scale);
	} else if (type == "subtitle") {
		_apply_subtitle(root, p_shot, p_node, p_time, p_fps, size, scale);
	}
}

// ---------------------------------------------------------------------------------------------
// Self-check.

String StudioKimyaText::self_test() {
	PackedStringArray failures;
	const auto check = [&](bool p_ok, const String &p_what) {
		if (!p_ok) {
			failures.push_back(p_what);
		}
	};
	const auto close_to = [](double a, double b) { return Math::abs(a - b) < 1e-6; };

	const Array srt = parse_srt("1\r\n00:00:01,500 --> 00:00:03,000\r\nHello\r\nworld\r\n\r\n2\n00:01:00,000 --> 00:01:02,250 X1:10\nBye\n");
	check(srt.size() == 2, "srt: two cues");
	if (srt.size() == 2) {
		const Dictionary a = srt[0];
		const Dictionary b = srt[1];
		check(close_to(a["start"], 1.5) && close_to(a["end"], 3.0) && String(a["text"]) == "Hello\nworld", "srt: first cue");
		check(close_to(b["start"], 60.0) && close_to(b["end"], 62.25) && String(b["text"]) == "Bye", "srt: second cue");
	}

	const Array lrc = parse_lrc("[ar:Someone]\n[00:01.00]One\n[00:03.50][00:10.00]Two\n[00:05.00]\n[00:12.00]Three", 4.0);
	check(lrc.size() == 4, "lrc: four cues (one line has two tags; the empty line only ends a cue)");
	if (lrc.size() == 4) {
		check(close_to(Dictionary(lrc[0])["end"], 3.5), "lrc: a cue ends at the next tag");
		check(close_to(Dictionary(lrc[1])["end"], 5.0) && String(Dictionary(lrc[1])["text"]) == "Two", "lrc: an empty line ends a cue");
		check(close_to(Dictionary(lrc[2])["start"], 10.0) && close_to(Dictionary(lrc[2])["end"], 12.0), "lrc: repeated tag");
		check(close_to(Dictionary(lrc[3])["end"], 16.0), "lrc: last cue lasts the default duration");
	}
	check(String(cue_at(lrc, 4.0).get("text", "")) == "Two" && cue_at(lrc, 7.0).is_empty(), "cue_at");

	Dictionary node;
	node["keyframes"] = Dictionary();
	add_typewriter_keys(node, lrc);
	const Array keys = Dictionary(node["keyframes"])["typewriter"];
	check(keys.size() == 8, "typewriter: two keys per cue");
	check(close_to(StudioKimyaGraph::sample_curve(keys, 1.0), 0.0) && close_to(StudioKimyaGraph::sample_curve(keys, 2.0), 1.0) && close_to(StudioKimyaGraph::sample_curve(keys, 3.4), 1.0), "typewriter: rises and holds");

	const Vector<double> center = follower_ranks(5, "center_out", 1);
	check(center.size() == 5 && close_to(center[0], 2) && close_to(center[2], 0) && close_to(center[4], 2), "follower: center_out");
	const Vector<double> even = follower_ranks(4, "center_out", 1);
	check(close_to(even[1], 0) && close_to(even[2], 0) && close_to(even[0], 1), "follower: center_out, even count");
	const Vector<double> rtl = follower_ranks(3, "right_to_left", 1);
	check(close_to(rtl[0], 2) && close_to(rtl[2], 0), "follower: right_to_left");
	const Vector<double> random_a = follower_ranks(6, "random", 7);
	const Vector<double> random_b = follower_ranks(6, "random", 7);
	double sum = 0;
	bool same = true;
	for (int i = 0; i < 6; i++) {
		sum += random_a[i];
		same = same && close_to(random_a[i], random_b[i]);
	}
	check(close_to(sum, 15) && same, "follower: random is a repeatable permutation");
	return String("; ").join(failures);
}
