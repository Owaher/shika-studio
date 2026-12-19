/**************************************************************************/
/*  studio_kimya_keyframes.cpp                                            */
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

#include "studio_kimya_keyframes.h"

#include "core/input/input.h"
#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "editor/editor_string_names.h"
#include "editor/plugins/studio_drag_number.h"
#include "editor/plugins/studio_kimya_graph.h"
#include "editor/plugins/studio_theme.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/option_button.h"
#include "scene/gui/separator.h"
#include "scene/resources/style_box_flat.h"

static constexpr int GUTTER = 150;
static constexpr int RULER = 22;
static constexpr int ROW = 18;
static constexpr const char *COMPONENT_NAMES[] = { "X", "Y", "Z" };
static constexpr const char *COLOR_COMPONENT_NAMES[] = { "R", "G", "B", "A" };
static const Color COMPONENT_COLORS[] = { Color(1.0, 0.45, 0.45), Color(0.5, 0.95, 0.5), Color(0.5, 0.7, 1.0), Color(0.9, 0.9, 0.9) };
static const Color KEY_COLOR = Color(1.0, 0.8, 0.35);
static const Color PLAYHEAD_COLOR = Color(1.0, 0.35, 0.35);

Color studio_kimya_type_color(const String &p_type) {
	if (p_type == "camera") {
		return Color(0.95, 0.75, 0.25);
	} else if (p_type == "light") {
		return Color(0.9, 0.9, 0.55);
	} else if (p_type == "asset") {
		return Color(0.45, 0.8, 0.5);
	} else if (p_type == "character" || p_type == "puppet") {
		return Color(0.85, 0.55, 0.85);
	} else if (p_type == "text3d" || StudioKimyaGraph::is_overlay_type(p_type)) {
		return Color(0.4, 0.8, 0.85);
	} else if (p_type == "video_plane" || p_type == "image_plane") {
		return Color(0.35, 0.85, 0.7);
	} else if (p_type == "render") {
		return Color(1.0, 0.5, 0.35);
	}
	return Color(0.55, 0.7, 1.0); // Transform, Merge.
}

// The components of a number or a number array; empty for anything else (an animation name).
static Vector<double> _comps(const Variant &p_value) {
	Vector<double> comps;
	if (p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT) {
		comps.push_back(p_value);
	} else if (p_value.get_type() == Variant::ARRAY) {
		const Array array = p_value;
		for (int i = 0; i < array.size(); i++) {
			comps.push_back(array[i]);
		}
	}
	return comps;
}

static double _time_of(const Variant &p_key) {
	return Dictionary(p_key).get("t", 0.0);
}

static int _index_of(const Array &p_keys, double p_time) {
	for (int i = 0; i < p_keys.size(); i++) {
		if (Math::abs(_time_of(p_keys[i]) - p_time) < StudioKimyaGraph::KEY_TIME_EPSILON) {
			return i;
		}
	}
	return -1;
}

static void _diamond(CanvasItem *p_item, const Vector2 &p_at, real_t p_radius, const Color &p_color) {
	const Vector<Vector2> points = { p_at + Vector2(0, -p_radius), p_at + Vector2(p_radius, 0), p_at + Vector2(0, p_radius), p_at + Vector2(-p_radius, 0) };
	p_item->draw_colored_polygon(points, p_color);
}

// ---------------------------------------------------------------------------------------------
// StudioKimyaIconButton.

void StudioKimyaIconButton::_notification(int p_what) {
	if (p_what != NOTIFICATION_DRAW) {
		return;
	}
	const real_t u = EDSCALE;
	const Point2 c = (get_size() * 0.5).floor();
	Color color = Color(0.9, 0.92, 0.94);
	if (is_disabled()) {
		color.a = 0.3;
	} else if (is_toggle_mode() && is_pressed()) {
		color = symbol == ICON_AUTO_KEY ? Color(1.0, 0.35, 0.35) : KEY_COLOR;
	}
	const auto at = [&](real_t p_x, real_t p_y) {
		return c + Vector2(p_x, p_y) * u;
	};
	const auto line = [&](real_t p_x0, real_t p_y0, real_t p_x1, real_t p_y1) {
		draw_line(at(p_x0, p_y0), at(p_x1, p_y1), color, 1.5 * u, true);
	};
	const auto triangle = [&](const Point2 &p_a, const Point2 &p_b, const Point2 &p_c) {
		draw_colored_polygon(Vector<Point2>({ p_a, p_b, p_c }), color);
	};
	switch (symbol) {
		case ICON_DOPE:
			_diamond(this, c, 6 * u, color);
			break;
		case ICON_CURVES: {
			Vector<Point2> wave;
			for (int i = 0; i <= 16; i++) {
				wave.push_back(at(-7 + i * 0.875, -4 * float(Math::sin(i / 16.0 * Math::TAU))));
			}
			draw_polyline(wave, color, 1.5 * u, true);
		} break;
		case ICON_PLAY:
			triangle(at(-4, -6), at(6, 0), at(-4, 6));
			break;
		case ICON_PAUSE:
			draw_rect(Rect2(at(-5, -6), Size2(3, 12) * u), color);
			draw_rect(Rect2(at(2, -6), Size2(3, 12) * u), color);
			break;
		case ICON_STOP:
			draw_rect(Rect2(at(-5, -5), Size2(10, 10) * u), color);
			break;
		case ICON_KEY_POSITION:
			line(-7, 0, 7, 0);
			line(0, -7, 0, 7);
			triangle(at(7, -3), at(10, 0), at(7, 3));
			triangle(at(-3, -7), at(0, -10), at(3, -7));
			break;
		case ICON_KEY_ROTATION:
			draw_arc(c, 6 * u, 0.6, Math::TAU - 0.4, 20, color, 1.5 * u, true);
			triangle(at(3, -4), at(9, -3), at(6, 2));
			break;
		case ICON_KEY_SCALE:
			draw_rect(Rect2(at(-7, -1), Size2(8, 8) * u), color, false, 1.5 * u);
			line(1, -1, 7, -7);
			triangle(at(3, -7), at(8, -8), at(7, -3));
			break;
		case ICON_KEY_ALL:
			_diamond(this, at(-3, 0), 5 * u, color);
			line(3, -4, 9, -4);
			line(6, -7, 6, -1);
			break;
		case ICON_PREVIOUS_KEY:
			line(-6, -6, -6, 6);
			triangle(at(6, -6), at(-4, 0), at(6, 6));
			break;
		case ICON_NEXT_KEY:
			line(6, -6, 6, 6);
			triangle(at(-6, -6), at(4, 0), at(-6, 6));
			break;
		case ICON_AUTO_KEY:
			draw_arc(c, 6.5 * u, 0, Math::TAU, 24, color, 1.5 * u, true);
			draw_circle(c, 3 * u, color);
			break;
		case ICON_ALL_NODES:
			for (int i = -1; i <= 1; i++) {
				_diamond(this, at(-6, i * 5), 2 * u, color);
				line(-2, i * 5, 7, i * 5);
			}
			break;
		case ICON_GRAPH:
			draw_rect(Rect2(at(-8, -6), Size2(6, 5) * u), color, false, 1.5 * u);
			draw_rect(Rect2(at(2, 1), Size2(6, 5) * u), color, false, 1.5 * u);
			line(-2, -3.5, 2, 3.5);
			break;
		case ICON_DELETE:
			line(-5, -5, 5, 5);
			line(-5, 5, 5, -5);
			break;
		case ICON_ALIGN:
			line(-7, 4, 7, -4);
			draw_circle(at(-7, 4), 2.5 * u, color);
			draw_circle(at(7, -4), 2.5 * u, color);
			_diamond(this, c, 3.5 * u, color);
			break;
	}
}

void StudioKimyaIconButton::set_symbol(Icon p_symbol) {
	symbol = p_symbol;
	queue_redraw();
}

StudioKimyaIconButton::StudioKimyaIconButton() {
	set_focus_mode(FOCUS_NONE); // The key view keeps the keyboard.
	set_custom_minimum_size(Size2(28, 24) * EDSCALE);
}

// ---------------------------------------------------------------------------------------------
// StudioKimyaTimecode.

void StudioKimyaTimecode::set_time(double p_time, double p_duration, double p_fps) {
	current = vformat("%03d  %.2fs", int(Math::floor(p_time * p_fps + 1e-6)), p_time);
	total = vformat("/ %03d  %.2fs", int(Math::floor(p_duration * p_fps + 1e-6)), p_duration);
	set_tooltip_text(vformat(TTR("Frame and time of the playhead / of the shot, at %d fps."), int(p_fps)));
	update_minimum_size();
	queue_redraw();
}

Size2 StudioKimyaTimecode::get_minimum_size() const {
	const Ref<Font> font = get_theme_font(SNAME("source"), EditorStringName(EditorFonts));
	const real_t width = font->get_string_size(current + "  " + total, HORIZONTAL_ALIGNMENT_LEFT, -1, StudioTheme::value_font_size()).x;
	return Size2(width + 16 * EDSCALE, 24 * EDSCALE);
}

void StudioKimyaTimecode::_notification(int p_what) {
	if (p_what != NOTIFICATION_DRAW) {
		return;
	}
	Ref<StyleBoxFlat> pill;
	pill.instantiate();
	pill->set_bg_color(Color(0.06, 0.07, 0.09));
	pill->set_corner_radius_all(int(10 * EDSCALE));
	draw_style_box(pill, Rect2(Point2(), get_size()));
	const Ref<Font> font = get_theme_font(SNAME("source"), EditorStringName(EditorFonts));
	const int font_size = StudioTheme::value_font_size();
	const real_t y = get_size().y * 0.5 + font_size * 0.35;
	const real_t x = 8 * EDSCALE;
	draw_string(font, Point2(x, y), current, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, StudioTheme::value_color());
	draw_string(font, Point2(x + font->get_string_size(current + "  ", HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x, y), total, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, StudioTheme::meta_color());
}

// ---------------------------------------------------------------------------------------------
// StudioKimyaKeyframes: keys.

Array StudioKimyaKeyframes::_keys(const String &p_node, const String &p_param) const {
	const Dictionary keyframes = StudioKimyaGraph::find_node(shot, p_node).get("keyframes", Dictionary());
	const Variant keys = keyframes.get(p_param, Variant());
	return keys.get_type() == Variant::ARRAY ? Array(keys) : Array();
}

Vector<StudioKimyaKeyframes::KeyId> StudioKimyaKeyframes::_keys_at(const String &p_node, double p_time) const {
	Vector<KeyId> found;
	const Dictionary keyframes = StudioKimyaGraph::find_node(shot, p_node).get("keyframes", Dictionary());
	const Array params = keyframes.keys();
	for (int i = 0; i < params.size(); i++) {
		const Array keys = keyframes[params[i]];
		const int index = _index_of(keys, p_time);
		if (index >= 0) {
			found.push_back({ p_node, params[i], _time_of(keys[index]) });
		}
	}
	return found;
}

Vector<double> StudioKimyaKeyframes::_node_times(const String &p_node) const {
	Vector<double> times;
	const Dictionary keyframes = StudioKimyaGraph::find_node(shot, p_node).get("keyframes", Dictionary());
	const Array params = keyframes.keys();
	for (int i = 0; i < params.size(); i++) {
		const Array keys = keyframes[params[i]];
		for (int k = 0; k < keys.size(); k++) {
			const double t = _time_of(keys[k]);
			bool known = false;
			for (const double other : times) {
				known = known || Math::abs(other - t) < StudioKimyaGraph::KEY_TIME_EPSILON;
			}
			if (!known) {
				times.push_back(t);
			}
		}
	}
	times.sort();
	return times;
}

Vector<String> StudioKimyaKeyframes::_animated_ids() const {
	Vector<String> ids;
	const Array nodes = shot.get("nodes", Array());
	for (int i = 0; i < nodes.size(); i++) {
		const Dictionary node = nodes[i];
		const bool active = !Dictionary(node.get("keyframes", Dictionary())).is_empty() || !Array(Dictionary(node.get("params", Dictionary())).get("moves", Array())).is_empty();
		if (active) {
			ids.push_back(node["id"]);
		}
	}
	return ids;
}

Vector<StudioKimyaKeyframes::Row> StudioKimyaKeyframes::_rows() const {
	Vector<Row> rows;
	for (const String &id : _animated_ids()) {
		if (selected_only && id != selected_id) {
			continue;
		}
		rows.push_back({ id, String() });
		if (folded.has(id)) {
			continue;
		}
		const Array params = Dictionary(StudioKimyaGraph::find_node(shot, id).get("keyframes", Dictionary())).keys();
		for (int i = 0; i < params.size(); i++) {
			rows.push_back({ id, params[i] });
		}
	}
	return rows;
}

bool StudioKimyaKeyframes::_same(const KeyId &p_a, const KeyId &p_b) {
	return p_a.node == p_b.node && p_a.param == p_b.param && Math::abs(p_a.t - p_b.t) < StudioKimyaGraph::KEY_TIME_EPSILON;
}

bool StudioKimyaKeyframes::_is_selected(const KeyId &p_key) const {
	for (const KeyId &key : selection) {
		if (_same(key, p_key)) {
			return true;
		}
	}
	return false;
}

void StudioKimyaKeyframes::_select_key(const KeyId &p_key) {
	if (!_is_selected(p_key)) {
		selection.push_back(p_key);
	}
}

void StudioKimyaKeyframes::_deselect_key(const KeyId &p_key) {
	for (int i = selection.size() - 1; i >= 0; i--) {
		if (_same(selection[i], p_key)) {
			selection.remove_at(i);
		}
	}
}

// Keys that are gone (deleted, undone) leave the selection.
void StudioKimyaKeyframes::_prune_selection() {
	for (int i = selection.size() - 1; i >= 0; i--) {
		if (_index_of(_keys(selection[i].node, selection[i].param), selection[i].t) < 0) {
			selection.remove_at(i);
		}
	}
	if (has_primary && !_is_selected(primary)) {
		has_primary = false;
	}
	if (!has_primary && !selection.is_empty()) {
		primary = selection[selection.size() - 1];
		has_primary = true;
	}
}

// Moves p_keys by p_dt seconds, all or none: none may leave the shot or land on a key that stays.
bool StudioKimyaKeyframes::_move_selection(double p_dt, const Vector<KeyId> &p_keys) {
	if (Math::abs(p_dt) < StudioKimyaGraph::KEY_TIME_EPSILON || p_keys.is_empty()) {
		return false;
	}
	const auto moving = [&](const KeyId &p_key) {
		for (const KeyId &key : p_keys) {
			if (_same(key, p_key)) {
				return true;
			}
		}
		return false;
	};
	for (const KeyId &key : p_keys) {
		const double to = key.t + p_dt;
		if (to < -StudioKimyaGraph::KEY_TIME_EPSILON || to > duration + StudioKimyaGraph::KEY_TIME_EPSILON) {
			return false;
		}
		const Array keys = _keys(key.node, key.param);
		const int hit = _index_of(keys, to);
		if (hit >= 0 && !moving({ key.node, key.param, _time_of(keys[hit]) })) {
			return false;
		}
	}
	// The key dictionaries are found first, so a moved key can't be found again at its new time.
	Vector<Dictionary> found;
	for (const KeyId &key : p_keys) {
		const Array keys = _keys(key.node, key.param);
		const int index = _index_of(keys, key.t);
		found.push_back(index >= 0 ? Dictionary(keys[index]) : Dictionary());
	}
	for (int i = 0; i < p_keys.size(); i++) {
		if (!found[i].is_empty()) {
			Dictionary key = found[i]; // Shared with the shot.
			key["t"] = CLAMP(p_keys[i].t + p_dt, 0.0, duration);
		}
	}
	for (const KeyId &key : p_keys) {
		Array keys = _keys(key.node, key.param);
		StudioKimyaGraph::sort_keys(keys);
	}
	const auto shift = [&](KeyId &r_key) {
		if (moving(r_key)) {
			r_key.t = CLAMP(r_key.t + p_dt, 0.0, duration);
		}
	};
	// `moving` compares against p_keys, which may be the selection itself: shift a copy.
	Vector<KeyId> shifted = selection;
	for (int i = 0; i < shifted.size(); i++) {
		shift(shifted.write[i]);
	}
	KeyId new_primary = primary;
	shift(new_primary);
	KeyId new_anchor = anchor;
	shift(new_anchor);
	selection = shifted;
	primary = new_primary;
	anchor = new_anchor;
	return true;
}

void StudioKimyaKeyframes::_changed() {
	if (actions.changed.is_valid()) {
		actions.changed.call();
	}
	_redraw();
}

void StudioKimyaKeyframes::_status(const String &p_text) const {
	if (actions.status.is_valid()) {
		actions.status.call(p_text);
	}
}

void StudioKimyaKeyframes::delete_selected() {
	if (selection.is_empty()) {
		return;
	}
	for (const KeyId &key : selection) {
		Array keys = _keys(key.node, key.param);
		const int index = _index_of(keys, key.t);
		if (index < 0) {
			continue;
		}
		keys.remove_at(index);
		if (keys.is_empty()) {
			const Dictionary node = StudioKimyaGraph::find_node(shot, key.node);
			Dictionary keyframes = node["keyframes"];
			keyframes.erase(key.param);
		}
	}
	selection.clear();
	has_primary = false;
	_changed();
}

Array StudioKimyaKeyframes::_selection_entries() const {
	Array entries;
	for (const KeyId &key : selection) {
		const Array keys = _keys(key.node, key.param);
		const int index = _index_of(keys, key.t);
		if (index >= 0) {
			Dictionary entry;
			entry["node"] = key.node;
			entry["param"] = key.param;
			entry["key"] = Dictionary(keys[index]).duplicate(true);
			entries.push_back(entry);
		}
	}
	return entries;
}

// Puts copied keys into the shot, p_offset seconds later, replacing keys already at those times. With p_retarget,
// keys that all came from one node go to the selected node instead.
bool StudioKimyaKeyframes::_insert(const Array &p_entries, double p_offset, bool p_retarget) {
	bool one_source = true;
	for (int i = 0; i < p_entries.size(); i++) {
		const Dictionary entry = p_entries[i];
		one_source = one_source && String(entry["node"]) == String(Dictionary(p_entries[0])["node"]);
		if (_time_of(entry["key"]) + p_offset > duration + StudioKimyaGraph::KEY_TIME_EPSILON) {
			_status(TTR("Not pasted: a key would land past the end of the shot."));
			return false;
		}
	}
	Vector<KeyId> added;
	for (int i = 0; i < p_entries.size(); i++) {
		const Dictionary entry = p_entries[i];
		const String param = entry["param"];
		const String target = (p_retarget && one_source && !selected_id.is_empty()) ? selected_id : String(entry["node"]);
		Dictionary node = StudioKimyaGraph::find_node(shot, target);
		if (node.is_empty()) {
			continue;
		}
		const bool animation = param == StudioKimyaGraph::ANIMATION_PARAM && String(node.get("type", String())) == "character";
		if (!animation && !Dictionary(node.get("params", Dictionary())).has(param)) {
			continue;
		}
		if (!node.has("keyframes")) {
			node["keyframes"] = Dictionary();
		}
		Dictionary keyframes = node["keyframes"];
		if (!keyframes.has(param)) {
			keyframes[param] = Array();
		}
		Array keys = keyframes[param];
		Dictionary key = Dictionary(entry["key"]).duplicate(true);
		const double t = CLAMP(_time_of(key) + p_offset, 0.0, duration);
		key["t"] = t;
		const int existing = _index_of(keys, t);
		if (existing >= 0) {
			keys[existing] = key;
		} else {
			keys.push_back(key);
		}
		StudioKimyaGraph::sort_keys(keys);
		added.push_back({ target, param, t });
	}
	if (added.is_empty()) {
		_status(TTR("Not pasted: the selected node has none of the copied parameters."));
		return false;
	}
	selection = added;
	primary = added[added.size() - 1];
	has_primary = true;
	_changed();
	return true;
}

void StudioKimyaKeyframes::copy_selected() {
	if (selection.is_empty()) {
		_status(TTR("Select keyframes to copy."));
		return;
	}
	clipboard = _selection_entries();
	_status(vformat(TTR("Copied %d key(s)."), clipboard.size()));
}

void StudioKimyaKeyframes::cut_selected() {
	if (selection.is_empty()) {
		return;
	}
	copy_selected();
	delete_selected();
}

void StudioKimyaKeyframes::paste_at_playhead() {
	if (clipboard.is_empty()) {
		return;
	}
	double first = 1e30;
	for (int i = 0; i < clipboard.size(); i++) {
		first = MIN(first, _time_of(Dictionary(clipboard[i])["key"]));
	}
	_insert(clipboard, time - first, true);
}

void StudioKimyaKeyframes::duplicate_selected() {
	if (selection.is_empty()) {
		return;
	}
	const Array entries = _selection_entries();
	double first = 1e30;
	double last = -1e30;
	for (const KeyId &key : selection) {
		first = MIN(first, key.t);
		last = MAX(last, key.t);
	}
	_insert(entries, last + 1.0 / fps - first, false); // Right after the selection.
}

// ---------------------------------------------------------------------------------------------
// Geometry.

real_t StudioKimyaKeyframes::_gutter() const {
	return GUTTER * EDSCALE;
}

real_t StudioKimyaKeyframes::_ruler_height() const {
	return RULER * EDSCALE;
}

real_t StudioKimyaKeyframes::_time_to_x(double p_time) const {
	return _gutter() + 8 * EDSCALE + real_t((p_time - time_start) * pixels_per_second);
}

double StudioKimyaKeyframes::_x_to_time(real_t p_x) const {
	return time_start + (p_x - _gutter() - 8 * EDSCALE) / pixels_per_second;
}

double StudioKimyaKeyframes::_snap(double p_time) const {
	return CLAMP(MIN(Math::round(p_time * fps) / fps, duration), 0.0, duration); // The end needn't be a whole frame.
}

real_t StudioKimyaKeyframes::_row_y(int p_row) const {
	return _ruler_height() + p_row * ROW * EDSCALE - scroll_y; // The row's top.
}

int StudioKimyaKeyframes::_row_at(real_t p_y) const {
	return p_y < _ruler_height() ? -1 : int((p_y - _ruler_height() + scroll_y) / (ROW * EDSCALE));
}

real_t StudioKimyaKeyframes::_value_to_y(double p_value) const {
	const real_t height = MAX(canvas->get_size().y - _ruler_height(), real_t(1));
	return canvas->get_size().y - real_t((p_value - value_min) / MAX(value_max - value_min, 1e-9)) * height;
}

double StudioKimyaKeyframes::_y_to_value(real_t p_y) const {
	const real_t height = MAX(canvas->get_size().y - _ruler_height(), real_t(1));
	return value_min + (canvas->get_size().y - p_y) / height * (value_max - value_min);
}

real_t StudioKimyaKeyframes::_max_scroll() const {
	return MAX(real_t(0), _rows().size() * ROW * EDSCALE - (canvas->get_size().y - _ruler_height()));
}

void StudioKimyaKeyframes::_fit(double p_from, double p_to) {
	const real_t width = MAX(canvas->get_size().x - _gutter() - 20 * EDSCALE, real_t(1));
	time_start = p_from;
	pixels_per_second = width / MAX(p_to - p_from, 0.01);
}

void StudioKimyaKeyframes::_zoom_time(real_t p_x, double p_factor) {
	const double at = _x_to_time(p_x);
	const double width = MAX(double(canvas->get_size().x - _gutter()), 1.0);
	const double previous = pixels_per_second;
	pixels_per_second = CLAMP(pixels_per_second * p_factor, width / (duration * 4.0), 4000.0 * EDSCALE);
	time_start = at - (at - time_start) * previous / pixels_per_second;
	auto_fit = false;
}

// Every key in the shot; in Curves, the values too.
void StudioKimyaKeyframes::fit_all() {
	double first = 1e30;
	double last = -1e30;
	for (const String &id : _animated_ids()) {
		for (const double t : _node_times(id)) {
			first = MIN(first, t);
			last = MAX(last, t);
		}
	}
	if (first > last) {
		first = 0.0;
		last = duration;
	}
	const double pad = MAX((last - first) * 0.05, 0.25);
	auto_fit = false;
	_fit(first - pad, last + pad);
	value_zoomed = false;
	scroll_y = 0.0;
	_redraw();
}

bool StudioKimyaKeyframes::_is_text_curve(const Array &p_keys) const {
	return !p_keys.is_empty() && Dictionary(p_keys[0]).get("v", Variant()).get_type() == Variant::STRING;
}

int StudioKimyaKeyframes::_primary_index(const Array &p_keys) const {
	return (has_primary && primary.node == selected_id && primary.param == curve_param) ? _index_of(p_keys, primary.t) : -1;
}

bool StudioKimyaKeyframes::_tip(const Array &p_keys, int p_component, bool p_out, Point2 &r_point) const {
	const int index = _primary_index(p_keys);
	double dt = 0.0;
	double dv = 0.0;
	if (index < 0 || !StudioKimyaGraph::get_handle(p_keys, index, p_component, p_out, dt, dv)) {
		return false;
	}
	const Vector<double> comps = _comps(Dictionary(p_keys[index]).get("v", Variant()));
	const double value = p_component < comps.size() ? comps[p_component] : 0.0;
	r_point = Point2(_time_to_x(_time_of(p_keys[index]) + dt), _value_to_y(value + dv));
	return true;
}

void StudioKimyaKeyframes::_update_value_range() {
	if (value_zoomed || drag == DRAG_KEYS || drag == DRAG_HANDLE) {
		return; // The user's own view, or frozen so it doesn't slide under the cursor.
	}
	const Array keys = _keys(selected_id, curve_param);
	value_min = 1e30;
	value_max = -1e30;
	for (int s = 0; s <= 100 && !keys.is_empty(); s++) {
		const Vector<double> comps = _comps(StudioKimyaGraph::sample_curve(keys, duration * s / 100.0));
		for (int c = 0; c < comps.size(); c++) {
			if (curve_component < 0 || curve_component == c) {
				value_min = MIN(value_min, comps[c]);
				value_max = MAX(value_max, comps[c]);
			}
		}
	}
	if (value_min > value_max) {
		value_min = 0.0;
		value_max = 1.0;
	}
	const double pad = MAX((value_max - value_min) * 0.15, 0.5);
	value_min -= pad;
	value_max += pad;
}

// ---------------------------------------------------------------------------------------------
// Drawing.

void StudioKimyaKeyframes::_draw() {
	if (auto_fit) {
		_fit(0.0, duration);
	}
	scroll_y = CLAMP(scroll_y, real_t(0), _max_scroll());
	canvas->draw_rect(Rect2(Point2(), canvas->get_size()), Color(0.09, 0.1, 0.12));
	if (curves_mode) {
		_draw_curves();
	} else {
		_draw_dope();
	}
	_draw_ruler(); // Over the rows that scrolled up.

	const real_t x = _time_to_x(time);
	if (x >= _gutter()) {
		canvas->draw_line(Vector2(x, 0), Vector2(x, canvas->get_size().y), PLAYHEAD_COLOR, 1.5 * EDSCALE);
		const Vector<Vector2> head = { Vector2(x - 6 * EDSCALE, 0), Vector2(x + 6 * EDSCALE, 0), Vector2(x, 9 * EDSCALE) };
		canvas->draw_colored_polygon(head, PLAYHEAD_COLOR);
	}
	if (drag == DRAG_BOX) {
		const Rect2 box = Rect2(press, box_to - press).abs();
		canvas->draw_rect(box, Color(0.3, 0.6, 1.0, 0.15));
		canvas->draw_rect(box, Color(0.3, 0.6, 1.0, 0.9), false, 1.0 * EDSCALE);
	}
}

void StudioKimyaKeyframes::_draw_ruler() {
	const Size2 size = canvas->get_size();
	const real_t ruler = _ruler_height();
	const Ref<Font> font = canvas->get_theme_font(SNAME("source"), EditorStringName(EditorFonts));
	const int font_size = StudioTheme::value_font_size();
	canvas->draw_rect(Rect2(0, 0, size.x, ruler), Color(0.14, 0.15, 0.18));

	// A tick per frame when there is room, and labelled frame numbers.
	const int frames = int(Math::floor(duration * fps + 1e-6));
	const real_t frame_width = real_t(pixels_per_second / fps);
	const int second = MAX(1, int(Math::round(fps)));
	int step = 0;
	const int candidates[] = { 1, 2, 5, 10, second / 2, second, second * 2, second * 5, second * 10, second * 30, second * 60 };
	for (const int candidate : candidates) {
		if (candidate > 0 && candidate * frame_width >= 44 * EDSCALE && (step == 0 || candidate < step)) {
			step = candidate;
		}
	}
	step = step == 0 ? second * 120 : step;
	const int first = MAX(0, int(Math::floor(_x_to_time(_gutter()) * fps)));
	const int last = MIN(frames, int(Math::ceil(_x_to_time(size.x) * fps)));
	if (frame_width >= 4 * EDSCALE) {
		for (int f = first; f <= last; f++) {
			const real_t x = _time_to_x(f / fps);
			if (x >= _gutter()) {
				canvas->draw_line(Vector2(x, ruler - 4 * EDSCALE), Vector2(x, ruler), Color(1, 1, 1, 0.25));
			}
		}
	}
	for (int f = first - first % step; f <= last; f += step) {
		const real_t x = _time_to_x(f / fps);
		if (x >= _gutter()) {
			canvas->draw_line(Vector2(x, ruler - 9 * EDSCALE), Vector2(x, ruler), Color(1, 1, 1, 0.45));
			canvas->draw_string(font, Vector2(x + 2 * EDSCALE, 11 * EDSCALE), itos(f), HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, StudioTheme::value_color());
		}
	}
	canvas->draw_rect(Rect2(0, 0, _gutter(), ruler), Color(0.14, 0.15, 0.18));
	int hidden = 0; // Selected keys the curve view isn't showing.
	for (const KeyId &key : selection) {
		hidden += (curves_mode && (key.node != selected_id || key.param != curve_param)) ? 1 : 0;
	}
	if (!selection.is_empty()) {
		const String note = hidden > 0 ? vformat(TTR("%d selected (%d not shown)"), selection.size(), hidden) : vformat(TTR("%d selected"), selection.size());
		canvas->draw_string(font, Vector2(6 * EDSCALE, 15 * EDSCALE), note, HORIZONTAL_ALIGNMENT_LEFT, _gutter() - 10 * EDSCALE, StudioTheme::meta_font_size(), StudioTheme::meta_color());
	}
}

void StudioKimyaKeyframes::_draw_dope() {
	const Size2 size = canvas->get_size();
	const real_t row_height = ROW * EDSCALE;
	const Ref<Font> font = canvas->get_theme_font(SNAME("font"), SNAME("Label"));
	const int font_size = StudioTheme::meta_font_size();
	const Vector<Row> rows = _rows();

	for (int s = MAX(0, int(Math::floor(_x_to_time(_gutter())))); s <= int(MIN(_x_to_time(size.x), duration)); s++) {
		const real_t x = _time_to_x(s);
		canvas->draw_line(Vector2(x, _ruler_height()), Vector2(x, size.y), Color(1, 1, 1, 0.08));
	}
	for (int r = 0; r < rows.size(); r++) {
		const real_t y = _row_y(r);
		if (y + row_height < _ruler_height() || y > size.y) {
			continue;
		}
		const Row &row = rows[r];
		const Dictionary node = StudioKimyaGraph::find_node(shot, row.node);
		const Color color = studio_kimya_type_color(node.get("type", String()));
		const real_t middle = y + row_height * 0.5;
		if (row.node == selected_id) {
			canvas->draw_rect(Rect2(0, y, size.x, row_height), Color(1, 1, 1, row.param.is_empty() ? 0.08 : 0.04));
		}
		if (row.param.is_empty()) {
			const Array moves = Dictionary(node.get("params", Dictionary())).get("moves", Array());
			for (int m = 0; m < moves.size(); m++) {
				const Dictionary move = moves[m];
				const double from = CLAMP(double(move.get("start", 0.0)), 0.0, duration);
				const double to = CLAMP(from + double(move.get("duration", 1.0)), from, duration);
				canvas->draw_rect(Rect2(_time_to_x(from), y + 2 * EDSCALE, MAX(_time_to_x(to) - _time_to_x(from), real_t(3)), row_height - 4 * EDSCALE), Color(0.95, 0.75, 0.25, 0.3));
			}
			for (const double t : _node_times(row.node)) {
				const Vector<KeyId> keys = _keys_at(row.node, t);
				int chosen = 0;
				for (const KeyId &key : keys) {
					chosen += _is_selected(key) ? 1 : 0;
				}
				const Color fill = chosen == 0 ? color : (chosen == keys.size() ? Color(1, 1, 1) : color.lerp(Color(1, 1, 1), 0.5));
				_diamond(canvas, Vector2(_time_to_x(t), middle), (chosen > 0 ? 6 : 5) * EDSCALE, fill);
			}
		} else {
			const Array keys = _keys(row.node, row.param);
			for (int k = 0; k < keys.size(); k++) {
				const double t = _time_of(keys[k]);
				const bool chosen = _is_selected({ row.node, row.param, t });
				_diamond(canvas, Vector2(_time_to_x(t), middle), (chosen ? 6 : 4.5) * EDSCALE, chosen ? Color(1, 1, 1) : KEY_COLOR);
				if (row.param == StudioKimyaGraph::ANIMATION_PARAM) {
					canvas->draw_string(font, Vector2(_time_to_x(t) + 8 * EDSCALE, middle + font_size * 0.4), String(Dictionary(keys[k]).get("v", String())), HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, Color(0.55, 0.9, 0.55));
				}
			}
		}
		// The gutter last, so keys scrolled past the start don't show under the names.
		canvas->draw_rect(Rect2(0, y, _gutter(), row_height), row.node == selected_id ? Color(0.15, 0.16, 0.19) : Color(0.11, 0.12, 0.14));
		if (row.param.is_empty()) {
			const Vector2 at = Vector2(9 * EDSCALE, middle);
			const real_t s = 3.5 * EDSCALE;
			const Vector<Vector2> arrow = folded.has(row.node)
					? Vector<Vector2>({ at + Vector2(-s * 0.5, -s), at + Vector2(s, 0), at + Vector2(-s * 0.5, s) })
					: Vector<Vector2>({ at + Vector2(-s, -s * 0.5), at + Vector2(s, -s * 0.5), at + Vector2(0, s) });
			canvas->draw_colored_polygon(arrow, StudioTheme::meta_color());
			canvas->draw_string(font, Vector2(18 * EDSCALE, middle + font_size * 0.4), String(node.get("name", row.node)), HORIZONTAL_ALIGNMENT_LEFT, _gutter() - 22 * EDSCALE, font_size, color);
		} else {
			canvas->draw_string(font, Vector2(30 * EDSCALE, middle + font_size * 0.4), row.param.capitalize(), HORIZONTAL_ALIGNMENT_LEFT, _gutter() - 34 * EDSCALE, font_size, StudioTheme::label_color());
		}
	}
	if (rows.is_empty()) {
		canvas->draw_string(font, Vector2(8 * EDSCALE, _ruler_height() + 16 * EDSCALE), TTR("No keys yet: key a value."), HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, StudioTheme::meta_color());
	}
}

void StudioKimyaKeyframes::_draw_curves() {
	const Size2 size = canvas->get_size();
	const Ref<Font> font = canvas->get_theme_font(SNAME("source"), EditorStringName(EditorFonts));
	const int font_size = StudioTheme::meta_font_size();
	_update_value_range();

	for (int s = MAX(0, int(Math::floor(_x_to_time(_gutter())))); s <= int(MIN(_x_to_time(size.x), duration)); s++) {
		const real_t x = _time_to_x(s);
		canvas->draw_line(Vector2(x, _ruler_height()), Vector2(x, size.y), Color(1, 1, 1, 0.06));
	}
	if (value_min < 0.0 && value_max > 0.0) {
		const real_t y = _value_to_y(0.0);
		canvas->draw_line(Vector2(_gutter(), y), Vector2(size.x, y), Color(1, 1, 1, 0.12));
	}
	const Array keys = _keys(selected_id, curve_param);
	const bool text = _is_text_curve(keys);
	const int count = keys.is_empty() ? 0 : _comps(Dictionary(keys[0]).get("v", Variant())).size();
	const int samples = MAX(2, int((size.x - _gutter()) / 3));
	for (int c = 0; c < count; c++) {
		if (curve_component >= 0 && curve_component != c) {
			continue;
		}
		const Color color = count == 1 ? KEY_COLOR : COMPONENT_COLORS[MIN(c, 3)];
		Vector<Vector2> points;
		for (int s = 0; s <= samples; s++) {
			const double t = CLAMP(_x_to_time(_gutter() + (size.x - _gutter()) * s / samples), 0.0, duration);
			const Vector<double> comps = _comps(StudioKimyaGraph::sample_curve(keys, t));
			points.push_back(Vector2(_time_to_x(t), _value_to_y(c < comps.size() ? comps[c] : 0.0)));
		}
		canvas->draw_polyline(points, color, 1.5 * EDSCALE, true);
		for (int k = 0; k < keys.size(); k++) {
			const Vector<double> comps = _comps(Dictionary(keys[k]).get("v", Variant()));
			const bool chosen = _is_selected({ selected_id, curve_param, _time_of(keys[k]) });
			_diamond(canvas, Vector2(_time_to_x(_time_of(keys[k])), _value_to_y(c < comps.size() ? comps[c] : 0.0)), (chosen ? 6 : 4.5) * EDSCALE, chosen ? Color(1, 1, 1) : color);
		}
		for (const bool out : { false, true }) {
			Point2 tip;
			if (_tip(keys, c, out, tip)) {
				const int index = _primary_index(keys);
				const Vector<double> comps = _comps(Dictionary(keys[index]).get("v", Variant()));
				const Vector2 key = Vector2(_time_to_x(_time_of(keys[index])), _value_to_y(c < comps.size() ? comps[c] : 0.0));
				canvas->draw_line(key, tip, Color(color, 0.85), 1.0 * EDSCALE, true);
				canvas->draw_circle(tip, 4.5 * EDSCALE, color.lightened(0.4));
			}
		}
	}
	if (text) {
		const real_t y = _ruler_height() + (size.y - _ruler_height()) * 0.5;
		for (int k = 0; k < keys.size(); k++) {
			const Dictionary key = keys[k];
			const real_t left = _time_to_x(_time_of(key));
			const real_t right = _time_to_x(k + 1 < keys.size() ? _time_of(keys[k + 1]) : duration);
			canvas->draw_line(Vector2(left, y), Vector2(right, y), Color(0.55, 0.9, 0.55, 0.55), 2.0 * EDSCALE);
			const bool chosen = _is_selected({ selected_id, curve_param, _time_of(key) });
			_diamond(canvas, Vector2(left, y), (chosen ? 7 : 5.5) * EDSCALE, chosen ? Color(1, 1, 1) : Color(0.55, 0.9, 0.55));
			canvas->draw_string(font, Vector2(left + 4 * EDSCALE, y - 10 * EDSCALE), String(key.get("v", String())), HORIZONTAL_ALIGNMENT_LEFT, MAX(right - left - 6 * EDSCALE, real_t(1)), font_size, Color(1, 1, 1, 0.85));
		}
	}

	// The gutter: what is shown and the value range.
	canvas->draw_rect(Rect2(0, _ruler_height(), _gutter(), size.y - _ruler_height()), Color(0.11, 0.12, 0.14));
	const Dictionary node = StudioKimyaGraph::find_node(shot, selected_id);
	if (!node.is_empty()) {
		canvas->draw_string(font, Vector2(6 * EDSCALE, _ruler_height() + 14 * EDSCALE), String(node.get("name", selected_id)), HORIZONTAL_ALIGNMENT_LEFT, _gutter() - 10 * EDSCALE, font_size, StudioTheme::label_color());
	}
	if (!text && !keys.is_empty()) {
		canvas->draw_string(font, Vector2(6 * EDSCALE, _ruler_height() + 30 * EDSCALE), String::num(value_max, 2), HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, StudioTheme::meta_color());
		canvas->draw_string(font, Vector2(6 * EDSCALE, size.y - 6 * EDSCALE), String::num(value_min, 2), HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, StudioTheme::meta_color());
	}
	if (keys.is_empty()) {
		canvas->draw_string(font, Vector2(_gutter() + 8 * EDSCALE, _ruler_height() + 16 * EDSCALE), node.is_empty() ? TTR("No node selected.") : TTR("No keys. Turn on a parameter's key button in the inspector."), HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, StudioTheme::meta_color());
	}
}

// ---------------------------------------------------------------------------------------------
// Input.

void StudioKimyaKeyframes::_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid()) {
		const MouseButton index = button->get_button_index();
		const Point2 position = button->get_position();
		const bool wheel_in = index == MouseButton::WHEEL_UP || index == MouseButton::WHEEL_LEFT;
		if (wheel_in || index == MouseButton::WHEEL_DOWN || index == MouseButton::WHEEL_RIGHT) {
			if (button->is_pressed()) {
				if (!button->is_shift_pressed()) {
					_zoom_time(position.x, wheel_in ? 1.25 : 0.8);
				} else if (curves_mode) {
					// Zooms values around the cursor.
					const double at = _y_to_value(position.y);
					const double factor = wheel_in ? 0.8 : 1.25;
					const double span = CLAMP((value_max - value_min) * factor, 0.001, 1000000.0);
					const double share = (at - value_min) / MAX(value_max - value_min, 1e-9);
					value_min = at - span * share;
					value_max = value_min + span;
					value_zoomed = true;
				} else {
					scroll_y += (wheel_in ? -1 : 1) * ROW * EDSCALE * 2;
				}
				_redraw();
			}
			canvas->accept_event();
			return;
		}
		if (index != MouseButton::LEFT && index != MouseButton::RIGHT && index != MouseButton::MIDDLE) {
			return;
		}
		canvas->accept_event();
		if (!button->is_pressed()) {
			if (index == drag_button) {
				_release();
			}
			return;
		}
		if (drag != DRAG_NONE) {
			return;
		}
		canvas->grab_focus();
		press = position;
		box_to = position;
		moved = false;
		drag_button = index;
		const bool space = Input::get_singleton()->is_key_pressed(Key::SPACE);
		if (index != MouseButton::LEFT || space) {
			drag = DRAG_PAN;
			space_used = space_used || space;
		} else {
			_press_left(position, button->is_shift_pressed());
		}
		_redraw();
		return;
	}
	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid() && drag != DRAG_NONE) {
		_motion(motion);
		canvas->accept_event();
	}
}

void StudioKimyaKeyframes::_press_left(const Point2 &p_position, bool p_shift) {
	if (p_position.y < _ruler_height()) {
		if (p_position.x >= _gutter()) {
			drag = DRAG_SCRUB;
			actions.seek.call(_snap(_x_to_time(p_position.x)));
		}
		return;
	}
	const real_t reach = 7 * EDSCALE;
	if (curves_mode) {
		const Array keys = _keys(selected_id, curve_param);
		const bool text = _is_text_curve(keys);
		const int count = keys.is_empty() ? 0 : _comps(Dictionary(keys[0]).get("v", Variant())).size();
		// A handle tip of the primary key comes first.
		real_t best = reach;
		for (int c = 0; c < count; c++) {
			for (const bool out : { false, true }) {
				Point2 tip;
				if ((curve_component < 0 || curve_component == c) && _tip(keys, c, out, tip) && tip.distance_to(p_position) < best) {
					best = tip.distance_to(p_position);
					handle_side = out ? 1 : -1;
					drag_component = c;
					drag = DRAG_HANDLE;
				}
			}
		}
		if (drag == DRAG_HANDLE) {
			return;
		}
		int hit = -1;
		best = reach + 1;
		drag_component = 0;
		for (int k = 0; k < keys.size(); k++) {
			const Vector<double> comps = _comps(Dictionary(keys[k]).get("v", Variant()));
			const real_t x = _time_to_x(_time_of(keys[k]));
			for (int c = 0; c < count; c++) {
				const real_t d = Vector2(x, _value_to_y(comps.size() > c ? comps[c] : 0.0)).distance_to(p_position);
				if ((curve_component < 0 || curve_component == c) && d < best) {
					best = d;
					hit = k;
					drag_component = c;
				}
			}
			if (text) {
				const real_t d = Vector2(x, _ruler_height() + (canvas->get_size().y - _ruler_height()) * 0.5).distance_to(p_position);
				if (d < best) {
					best = d;
					hit = k;
				}
			}
		}
		if (hit >= 0 && p_position.x >= _gutter()) {
			_press_keys({ { selected_id, curve_param, _time_of(keys[hit]) } }, p_shift);
			return;
		}
	} else {
		const Vector<Row> rows = _rows();
		const int r = _row_at(p_position.y);
		if (r >= 0 && r < rows.size()) {
			const Row row = rows[r];
			if (p_position.x < _gutter()) {
				if (row.param.is_empty() && p_position.x < 18 * EDSCALE) {
					if (folded.has(row.node)) {
						folded.erase(row.node);
					} else {
						folded.insert(row.node);
					}
				} else {
					if (row.node != selected_id) {
						actions.select_node.call(row.node);
					}
					if (!row.param.is_empty()) {
						set_param(row.param);
					}
				}
				return;
			}
			double hit_time = 0.0;
			real_t best = reach;
			bool hit = false;
			const Array keys = row.param.is_empty() ? Array() : _keys(row.node, row.param);
			const Vector<double> times = row.param.is_empty() ? _node_times(row.node) : Vector<double>();
			for (int i = 0; i < times.size() + keys.size(); i++) {
				const double t = i < times.size() ? times[i] : _time_of(keys[i - times.size()]);
				const real_t d = Math::abs(_time_to_x(t) - p_position.x);
				if (d < best) {
					best = d;
					hit_time = t;
					hit = true;
				}
			}
			if (hit) {
				const Vector<KeyId> found = row.param.is_empty() ? _keys_at(row.node, hit_time) : Vector<KeyId>({ { row.node, row.param, hit_time } });
				_press_keys(found, p_shift);
				if (!row.param.is_empty()) {
					set_param(row.param);
				}
				return;
			}
		}
	}
	drag = DRAG_PRESS;
	box_add = p_shift;
}

// A press on a diamond: it joins (or with Shift leaves) the selection, and a drag moves the whole selection.
void StudioKimyaKeyframes::_press_keys(const Vector<KeyId> &p_keys, bool p_shift) {
	if (p_keys.is_empty()) {
		return;
	}
	bool all = true;
	for (const KeyId &key : p_keys) {
		all = all && _is_selected(key);
	}
	if (p_shift && all) {
		for (const KeyId &key : p_keys) {
			_deselect_key(key);
		}
		_prune_selection();
		_refresh_toolbar();
		return;
	}
	if (!p_shift && !all) {
		selection.clear();
	}
	for (const KeyId &key : p_keys) {
		_select_key(key);
	}
	primary = p_keys[0];
	for (const KeyId &key : p_keys) {
		if (key.node == selected_id && key.param == curve_param) {
			primary = key;
		}
	}
	has_primary = true;
	anchor = primary;
	clicked = p_shift ? Vector<KeyId>() : p_keys;
	drag = DRAG_KEYS;
	const KeyId pressed = anchor; // Selecting the node redraws; keep our own copy.
	if (pressed.node != selected_id) {
		actions.select_node.call(pressed.node);
	}
	actions.seek.call(pressed.t);
}

void StudioKimyaKeyframes::_motion(const Ref<InputEventMouseMotion> &p_motion) {
	const Point2 position = p_motion->get_position();
	moved = moved || position.distance_to(press) > 3 * EDSCALE;
	switch (drag) {
		case DRAG_SCRUB:
			actions.seek.call(_snap(_x_to_time(position.x)));
			break;
		case DRAG_PAN: {
			const Vector2 by = p_motion->get_relative();
			time_start -= by.x / pixels_per_second;
			auto_fit = false;
			if (curves_mode) {
				const double dv = by.y / MAX(canvas->get_size().y - _ruler_height(), real_t(1)) * (value_max - value_min);
				value_min += dv;
				value_max += dv;
				value_zoomed = true;
			} else {
				scroll_y -= by.y;
			}
		} break;
		case DRAG_PRESS:
		case DRAG_BOX:
			if (moved) {
				drag = DRAG_BOX;
				box_to = position;
			}
			break;
		case DRAG_HANDLE: {
			Array keys = _keys(selected_id, curve_param);
			const int index = _primary_index(keys);
			if (index >= 0) {
				const Vector<double> comps = _comps(Dictionary(keys[index]).get("v", Variant()));
				const double value = drag_component < comps.size() ? comps[drag_component] : 0.0;
				StudioKimyaGraph::set_handle(keys, index, drag_component, handle_side > 0, _x_to_time(position.x) - _time_of(keys[index]), _y_to_value(position.y) - value, p_motion->is_shift_pressed());
				_changed();
			}
		} break;
		case DRAG_KEYS: {
			if (!moved) {
				break;
			}
			bool changed = _move_selection(_snap(_x_to_time(position.x)) - anchor.t, Vector<KeyId>(selection));
			// In Curves the pointer's height sets the value too, on the shown curve's selected keys.
			if (curves_mode && anchor.node == selected_id && anchor.param == curve_param) {
				const Array keys = _keys(selected_id, curve_param);
				const int at = _index_of(keys, anchor.t);
				const Vector<double> comps = at >= 0 ? _comps(Dictionary(keys[at]).get("v", Variant())) : Vector<double>();
				const double dv = drag_component < comps.size() ? _y_to_value(position.y) - comps[drag_component] : 0.0;
				for (int k = 0; k < keys.size() && !Math::is_zero_approx(dv); k++) {
					Dictionary key = keys[k]; // Shared with the shot.
					if (!_is_selected({ selected_id, curve_param, _time_of(key) })) {
						continue;
					}
					const Variant old = key.get("v", Variant());
					if (old.get_type() == Variant::ARRAY) {
						Array array = Array(old).duplicate();
						if (drag_component < array.size()) {
							array[drag_component] = double(array[drag_component]) + dv;
						}
						key["v"] = array;
						changed = true;
					} else if (old.get_type() != Variant::STRING) { // An animation key only moves in time.
						key["v"] = double(old) + dv;
						changed = true;
					}
				}
			}
			if (changed) {
				const double to = anchor.t;
				_changed();
				actions.seek.call(to);
			}
		} break;
		case DRAG_NONE:
			break;
	}
	_redraw();
}

void StudioKimyaKeyframes::_release() {
	const DragMode finished = drag;
	drag = DRAG_NONE;
	drag_button = MouseButton::NONE;
	if (finished == DRAG_BOX) {
		_finish_box(Rect2(press, box_to - press).abs());
	} else if (finished == DRAG_PRESS) {
		// A click on empty space: the playhead goes there, and the selection is dropped.
		if (!box_add) {
			selection.clear();
			has_primary = false;
		}
		const Vector<Row> rows = curves_mode ? Vector<Row>() : _rows();
		const int r = curves_mode ? -1 : _row_at(press.y);
		if (r >= 0 && r < rows.size() && rows[r].node != selected_id) {
			actions.select_node.call(rows[r].node);
		}
		if (press.x >= _gutter()) {
			actions.seek.call(_snap(_x_to_time(press.x)));
		}
	} else if (finished == DRAG_KEYS && !moved && !clicked.is_empty()) {
		selection = clicked; // A plain click leaves just what was clicked.
		_prune_selection();
	}
	_refresh_toolbar();
	_redraw();
}

void StudioKimyaKeyframes::_finish_box(const Rect2 &p_box) {
	if (!box_add) {
		selection.clear();
		has_primary = false;
	}
	if (curves_mode) {
		const Array keys = _keys(selected_id, curve_param);
		const bool text = _is_text_curve(keys);
		for (int k = 0; k < keys.size(); k++) {
			const Vector<double> comps = _comps(Dictionary(keys[k]).get("v", Variant()));
			const real_t x = _time_to_x(_time_of(keys[k]));
			bool inside = text && p_box.has_point(Vector2(x, _ruler_height() + (canvas->get_size().y - _ruler_height()) * 0.5));
			for (int c = 0; c < comps.size() && !inside; c++) {
				inside = (curve_component < 0 || curve_component == c) && p_box.has_point(Vector2(x, _value_to_y(comps[c])));
			}
			if (inside && x >= _gutter()) {
				_select_key({ selected_id, curve_param, _time_of(keys[k]) });
			}
		}
	} else {
		const Vector<Row> rows = _rows();
		for (int r = 0; r < rows.size(); r++) {
			const real_t middle = _row_y(r) + ROW * EDSCALE * 0.5;
			if (middle < p_box.position.y || middle > p_box.get_end().y || middle < _ruler_height()) {
				continue;
			}
			const Array keys = rows[r].param.is_empty() ? Array() : _keys(rows[r].node, rows[r].param);
			const Vector<double> times = rows[r].param.is_empty() ? _node_times(rows[r].node) : Vector<double>();
			for (int i = 0; i < times.size() + keys.size(); i++) {
				const double t = i < times.size() ? times[i] : _time_of(keys[i - times.size()]);
				const real_t x = _time_to_x(t);
				if (x < p_box.position.x || x > p_box.get_end().x || x < _gutter()) {
					continue;
				}
				if (rows[r].param.is_empty()) {
					for (const KeyId &key : _keys_at(rows[r].node, t)) {
						_select_key(key);
					}
				} else {
					_select_key({ rows[r].node, rows[r].param, t });
				}
			}
		}
	}
	_prune_selection();
}

// ---------------------------------------------------------------------------------------------
// Toolbar.

void StudioKimyaKeyframes::_set_mode(bool p_curves) {
	curves_mode = p_curves;
	_refresh_toolbar();
	_redraw();
}

void StudioKimyaKeyframes::_selected_only_toggled(bool p_pressed) {
	selected_only = !p_pressed; // The button is "all nodes".
	scroll_y = 0.0;
	_redraw();
}

void StudioKimyaKeyframes::set_param(const String &p_param) {
	curve_param = p_param;
	_refresh_toolbar();
	_redraw();
}

void StudioKimyaKeyframes::_param_selected(int p_index) {
	set_param(param_option->get_item_metadata(p_index));
}

void StudioKimyaKeyframes::_component_selected(int p_index) {
	curve_component = p_index - 1;
	_redraw();
}

// A typed time moves the primary key alone.
void StudioKimyaKeyframes::_time_typed(double p_value) {
	if (!has_primary) {
		return;
	}
	const KeyId key = primary;
	selection = { key };
	if (_move_selection(CLAMP(p_value, 0.0, duration) - key.t, { key })) {
		const double to = primary.t;
		_changed();
		actions.seek.call(to);
	} else {
		_refresh_toolbar();
	}
}

void StudioKimyaKeyframes::_interp_selected(int p_index) {
	const PackedStringArray interps = StudioKimyaGraph::get_interpolations();
	bool changed = false;
	for (const KeyId &selected : selection) {
		const Array keys = _keys(selected.node, selected.param);
		const int index = _index_of(keys, selected.t);
		if (index >= 0 && selected.param != StudioKimyaGraph::ANIMATION_PARAM) {
			Dictionary key = keys[index];
			key["interp"] = interps[CLAMP(p_index, 0, interps.size() - 1)];
			changed = true;
		}
	}
	if (changed) {
		_changed();
	}
}

void StudioKimyaKeyframes::_align_pressed() {
	Array keys = _keys(selected_id, curve_param);
	const int index = _primary_index(keys);
	if (index >= 0) {
		StudioKimyaGraph::align_handles(keys, index);
		_changed();
	}
}

void StudioKimyaKeyframes::_refresh_toolbar() {
	dope_button->set_pressed_no_signal(!curves_mode);
	curves_button->set_pressed_no_signal(curves_mode);
	for (Control *control : { (Control *)param_option, (Control *)component_option, (Control *)time_spin, (Control *)interp_option, (Control *)align_button }) {
		control->set_visible(curves_mode);
	}

	// The parameter list: rebuilt only when it changes, so an open drop-down survives playback.
	const Dictionary node = StudioKimyaGraph::find_node(shot, selected_id);
	const Dictionary params = node.is_empty() ? Dictionary() : Dictionary(node.get("params", Dictionary()));
	const Array names = params.keys();
	PackedStringArray animatable;
	for (int i = 0; i < names.size(); i++) {
		if (StudioKimyaGraph::is_animatable_param(names[i], params[names[i]])) {
			animatable.push_back(names[i]);
		}
	}
	if (String(node.get("type", String())) == "character") {
		animatable.push_back(StudioKimyaGraph::ANIMATION_PARAM); // Last, so it isn't the default without keys.
	}
	if (!animatable.has(curve_param)) {
		curve_param = animatable.is_empty() ? String() : animatable[0];
		for (const String &param : animatable) {
			if (StudioKimyaGraph::has_keys(node, param)) {
				curve_param = param; // The first keyed one.
				break;
			}
		}
	}
	String signature = selected_id;
	for (const String &param : animatable) {
		signature += (StudioKimyaGraph::has_keys(node, param) ? "|+" : "|-") + param;
	}
	if (signature != param_signature) {
		param_signature = signature;
		param_option->clear();
		for (int i = 0; i < animatable.size(); i++) {
			param_option->add_item(String(StudioKimyaGraph::has_keys(node, animatable[i]) ? U"\u25C6 " : U"   ") + animatable[i].capitalize());
			param_option->set_item_metadata(i, animatable[i]);
		}
	}
	for (int i = 0; i < param_option->get_item_count(); i++) {
		if (String(param_option->get_item_metadata(i)) == curve_param) {
			param_option->select(i);
		}
	}

	const int comps = _comps(params.get(curve_param, Variant())).size();
	const int items = comps > 1 ? comps + 1 : 0;
	if (component_option->get_item_count() != items) {
		component_option->clear();
		if (items > 0) {
			component_option->add_item(TTR("All"));
			for (int c = 0; c < comps; c++) {
				component_option->add_item(comps == 4 ? COLOR_COMPONENT_NAMES[c] : (c < 3 ? COMPONENT_NAMES[c] : "?"));
			}
		}
	}
	component_option->set_visible(curves_mode && items > 0);
	curve_component = items > 0 ? CLAMP(curve_component, -1, comps - 1) : -1;
	if (items > 0) {
		component_option->select(curve_component + 1);
	}

	const String identity = selected_id + ":" + curve_param;
	if (identity != value_identity) {
		value_identity = identity;
		value_zoomed = false;
	}

	const Array keys = has_primary ? _keys(primary.node, primary.param) : Array();
	const int index = has_primary ? _index_of(keys, primary.t) : -1;
	time_spin->set_editable(index >= 0);
	if (index >= 0) {
		time_spin->set_value_no_signal(primary.t);
	}
	interp_option->set_disabled(index < 0 || primary.param == StudioKimyaGraph::ANIMATION_PARAM);
	if (index >= 0) {
		interp_option->select(MAX(0, StudioKimyaGraph::get_interpolations().find(String(Dictionary(keys[index]).get("interp", "smooth")))));
	}
	const Array curve = _keys(selected_id, curve_param);
	const int at = _primary_index(curve);
	align_button->set_disabled(at < 0 || !bool(Dictionary(curve[at]).get("broken", false)));
	delete_button->set_disabled(selection.is_empty());
}

void StudioKimyaKeyframes::_redraw() {
	canvas->queue_redraw();
}

// ---------------------------------------------------------------------------------------------
// Public.

StudioKimyaIconButton *StudioKimyaKeyframes::_tool(StudioKimyaIconButton::Icon p_symbol, const String &p_tooltip, const Callable &p_callback) {
	StudioKimyaIconButton *button = memnew(StudioKimyaIconButton);
	button->set_symbol(p_symbol);
	button->set_tooltip_text(p_tooltip);
	if (p_callback.is_valid()) {
		button->connect(SceneStringName(pressed), p_callback);
	}
	bar->add_child(button);
	return button;
}

void StudioKimyaKeyframes::set_actions(const Actions &p_actions) {
	actions = p_actions;

	dope_button = _tool(StudioKimyaIconButton::ICON_DOPE, TTR("Dope Sheet (keys)"), callable_mp(this, &StudioKimyaKeyframes::_set_mode).bind(false));
	dope_button->set_toggle_mode(true);
	curves_button = _tool(StudioKimyaIconButton::ICON_CURVES, TTR("Curves"), callable_mp(this, &StudioKimyaKeyframes::_set_mode).bind(true));
	curves_button->set_toggle_mode(true);
	bar->add_child(memnew(VSeparator));
	play_button = _tool(StudioKimyaIconButton::ICON_PLAY, TTR("Play (Space)"), actions.play);
	_tool(StudioKimyaIconButton::ICON_STOP, TTR("Stop"), actions.stop);
	bar->add_child(memnew(VSeparator));
	_tool(StudioKimyaIconButton::ICON_KEY_POSITION, TTR("Key Position"), actions.key.bind(String("position")));
	_tool(StudioKimyaIconButton::ICON_KEY_ROTATION, TTR("Key Rotation"), actions.key.bind(String("rotation_deg")));
	_tool(StudioKimyaIconButton::ICON_KEY_SCALE, TTR("Key Scale"), actions.key.bind(String("scale")));
	_tool(StudioKimyaIconButton::ICON_KEY_ALL, TTR("Key Position, Rotation and Scale"), actions.key.bind(String()));
	bar->add_child(memnew(VSeparator));
	_tool(StudioKimyaIconButton::ICON_PREVIOUS_KEY, TTR("Previous Keyframe"), actions.step.bind(-1));
	_tool(StudioKimyaIconButton::ICON_NEXT_KEY, TTR("Next Keyframe"), actions.step.bind(1));
	auto_button = _tool(StudioKimyaIconButton::ICON_AUTO_KEY, TTR("Auto Key"), actions.auto_key);
	auto_button->set_toggle_mode(true);
	bar->add_child(memnew(VSeparator));
	StudioKimyaIconButton *all = _tool(StudioKimyaIconButton::ICON_ALL_NODES, TTR("Show All Animated Nodes (off: the selected node only)"), Callable());
	all->set_toggle_mode(true);
	all->set_pressed_no_signal(true);
	all->connect(SceneStringName(toggled), callable_mp(this, &StudioKimyaKeyframes::_selected_only_toggled));
	graph_button = _tool(StudioKimyaIconButton::ICON_GRAPH, TTR("Show / Hide Node Graph"), actions.graph);
	graph_button->set_toggle_mode(true);

	param_option = memnew(OptionButton);
	param_option->set_focus_mode(FOCUS_NONE);
	param_option->set_custom_minimum_size(Size2(120, 0) * EDSCALE);
	param_option->set_tooltip_text(TTR("The curve's parameter."));
	param_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioKimyaKeyframes::_param_selected));
	bar->add_child(param_option);
	component_option = memnew(OptionButton);
	component_option->set_focus_mode(FOCUS_NONE);
	component_option->set_tooltip_text(TTR("The curve's component."));
	component_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioKimyaKeyframes::_component_selected));
	bar->add_child(component_option);
	time_spin = memnew(StudioDragNumber);
	time_spin->set_step(0.001);
	time_spin->set_max(3600);
	time_spin->set_tooltip_text(TTR("The key's time in seconds."));
	time_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioKimyaKeyframes::_time_typed));
	bar->add_child(time_spin);
	interp_option = memnew(OptionButton);
	interp_option->set_focus_mode(FOCUS_NONE);
	const PackedStringArray interps = StudioKimyaGraph::get_interpolations();
	for (int i = 0; i < interps.size(); i++) {
		interp_option->add_item(interps[i].capitalize());
	}
	interp_option->set_tooltip_text(TTR("How the curve leaves the selected keys: Linear, Smooth (cubic) or Stepped (held until the next key)."));
	interp_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioKimyaKeyframes::_interp_selected));
	bar->add_child(interp_option);
	align_button = _tool(StudioKimyaIconButton::ICON_ALIGN, TTR("Align Handles"), callable_mp(this, &StudioKimyaKeyframes::_align_pressed));
	delete_button = _tool(StudioKimyaIconButton::ICON_DELETE, TTR("Delete Selected Keys (Delete)"), callable_mp(this, &StudioKimyaKeyframes::delete_selected));
	bar->add_child(memnew(VSeparator));
	timecode = memnew(StudioKimyaTimecode);
	bar->add_child(timecode);
	_refresh_toolbar();
}

void StudioKimyaKeyframes::set_data(const Dictionary &p_shot, const String &p_shot_path, const String &p_selected_id, double p_duration, double p_fps, double p_time) {
	if (shot_path != p_shot_path) {
		shot_path = p_shot_path;
		selection.clear();
		has_primary = false;
		folded.clear();
		auto_fit = true;
		scroll_y = 0.0;
		drag = DRAG_NONE;
	}
	shot = p_shot;
	if (selected_id != p_selected_id) {
		selected_id = p_selected_id;
		value_zoomed = false;
	}
	duration = MAX(p_duration, 0.01);
	fps = MAX(p_fps, 1.0);
	time = p_time;
	_prune_selection();
	timecode->set_time(time, duration, fps);
	_refresh_toolbar();
	_redraw();
}

void StudioKimyaKeyframes::set_playing(bool p_playing) {
	play_button->set_symbol(p_playing ? StudioKimyaIconButton::ICON_PAUSE : StudioKimyaIconButton::ICON_PLAY);
	play_button->set_tooltip_text(p_playing ? TTR("Pause (Space)") : TTR("Play (Space)"));
}

void StudioKimyaKeyframes::set_auto_key(bool p_pressed) {
	auto_button->set_pressed_no_signal(p_pressed);
}

void StudioKimyaKeyframes::set_graph_shown(bool p_shown) {
	graph_button->set_pressed_no_signal(p_shown);
}

bool StudioKimyaKeyframes::has_key_focus() const {
	return canvas->has_focus();
}

bool StudioKimyaKeyframes::is_pointed_at() const {
	return canvas->is_visible_in_tree() && Rect2(Point2(), canvas->get_size()).has_point(canvas->get_local_mouse_position());
}

void StudioKimyaKeyframes::arm_space() {
	space_armed = true;
	space_used = false;
}

bool StudioKimyaKeyframes::take_space_tap() {
	const bool tap = space_armed && !space_used;
	space_armed = false;
	return tap;
}

StudioKimyaKeyframes::StudioKimyaKeyframes() {
	bar = memnew(HFlowContainer);
	add_child(bar);
	canvas = memnew(Control);
	canvas->set_custom_minimum_size(Size2(0, 60) * EDSCALE);
	canvas->set_v_size_flags(SIZE_EXPAND_FILL);
	canvas->set_clip_contents(true);
	canvas->set_focus_mode(FOCUS_CLICK);
	canvas->set_tooltip_text(TTR("Drag a box to select keys (Shift adds), drag keys to retime them. Right, middle or Space+drag pans; the wheel zooms; Home fits all keys."));
	canvas->connect(SceneStringName(draw), callable_mp(this, &StudioKimyaKeyframes::_draw));
	canvas->connect(SceneStringName(gui_input), callable_mp(this, &StudioKimyaKeyframes::_gui_input));
	add_child(canvas);
}
