/**************************************************************************/
/*  studio_kimya_nodes_page.cpp                                           */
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

#include "studio_kimya_nodes_page.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/plugins/studio_editor_plugin.h" // StudioUI.
#include "editor/gui/editor_file_dialog.h"
#include "editor/plugins/studio_balloons.h"
#include "editor/plugins/studio_database_page.h"
#include "editor/plugins/studio_dialogue_boxes.h"
#include "editor/plugins/studio_kimya_project.h"
#include "editor/plugins/studio_kimya_puppet.h"
#include "editor/plugins/studio_kimya_text.h"
#include "editor/plugins/studio_lighting_presets.h"
#include "editor/plugins/studio_prop_builder.h"
#include "editor/plugins/studio_prop_viewport.h"
#include "editor/plugins/studio_scene3d_builder.h"
#include "editor/plugins/studio_tiles_3d.h"
#include "editor/plugins/studio_ui_fx.h"
#include "editor/themes/editor_scale.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/node_3d.h"
#include "scene/gui/aspect_ratio_container.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/color_picker.h"
#include "scene/gui/graph_edit.h"
#include "scene/gui/graph_node.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/option_button.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/separator.h"
#include "scene/gui/slider.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/split_container.h"

static constexpr const char *INT_KEYS[] = { "animate_on_n", "seed", "component", "frame", "tile_column", "tile_row" };
static constexpr const char *COMPONENT_NAMES[] = { "X", "Y", "Z" };
static constexpr const char *COLOR_COMPONENT_NAMES[] = { "R", "G", "B", "A" };
static const Color COMPONENT_COLORS[] = { Color(1.0, 0.45, 0.45), Color(0.5, 0.95, 0.5), Color(0.5, 0.7, 1.0), Color(0.9, 0.9, 0.9) };

static bool _is_int_key(const String &p_key) {
	for (const char *key : INT_KEYS) {
		if (p_key == key) {
			return true;
		}
	}
	return false;
}

static bool _number_comps(const Variant &p_value, Vector<double> &r_comps) {
	r_comps.clear();
	if (p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT) {
		r_comps.push_back(p_value);
		return true;
	}
	if (p_value.get_type() != Variant::ARRAY) {
		return false;
	}
	const Array array = p_value;
	for (int i = 0; i < array.size(); i++) {
		if (array[i].get_type() != Variant::INT && array[i].get_type() != Variant::FLOAT) {
			r_comps.clear();
			return false;
		}
		r_comps.push_back(array[i]);
	}
	return !r_comps.is_empty();
}

static Array _vec_array(const Vector3 &p_value) {
	Array array;
	array.push_back(p_value.x);
	array.push_back(p_value.y);
	array.push_back(p_value.z);
	return array;
}

static Array _pair(double p_x, double p_y) {
	Array array;
	array.push_back(p_x);
	array.push_back(p_y);
	return array;
}

static Array _color_array(const Color &p_color) {
	Array array;
	array.push_back(p_color.r);
	array.push_back(p_color.g);
	array.push_back(p_color.b);
	array.push_back(p_color.a);
	return array;
}

static Color _variant_color(const Variant &p_value) {
	if (p_value.get_type() == Variant::STRING) {
		return Color::html_is_valid(p_value) ? Color::html(p_value) : Color(1, 1, 1);
	}
	Vector<double> c;
	return (_number_comps(p_value, c) && c.size() >= 3) ? Color(c[0], c[1], c[2], c.size() > 3 ? c[3] : 1.0) : Color(1, 1, 1);
}

// ---------------------------------------------------------------------------------------------
// StudioKimyaCurveView.

int StudioKimyaCurveView::_component_count() const {
	if (keys.is_empty()) {
		return 0;
	}
	Vector<double> c;
	_number_comps(Dictionary(keys[0]).get("v", Variant()), c);
	return c.size();
}

double StudioKimyaCurveView::_key_component(int p_key, int p_component) const {
	Vector<double> c;
	_number_comps(Dictionary(keys[p_key]).get("v", Variant()), c);
	return p_component < c.size() ? c[p_component] : 0.0;
}

void StudioKimyaCurveView::_update_range() {
	value_min = 1e30;
	value_max = -1e30;
	const int count = _component_count();
	for (int s = 0; s <= 100; s++) {
		Vector<double> c;
		_number_comps(StudioKimyaGraph::sample_curve(keys, duration * s / 100.0), c);
		for (int i = 0; i < c.size(); i++) {
			if (component < 0 || component == i) {
				value_min = MIN(value_min, c[i]);
				value_max = MAX(value_max, c[i]);
			}
		}
	}
	if (count == 0 || value_min > value_max) {
		value_min = 0.0;
		value_max = 1.0;
	}
	const double pad = MAX((value_max - value_min) * 0.15, 0.5);
	value_min -= pad;
	value_max += pad;
}

Vector2 StudioKimyaCurveView::_point(double p_time, double p_value) const {
	const Size2 size = get_size();
	const double x = duration > 0.0 ? p_time / duration * size.x : 0.0;
	const double y = size.y - (p_value - value_min) / MAX(value_max - value_min, 1e-9) * size.y;
	return Vector2(x, y);
}

void StudioKimyaCurveView::set_curve(const Array &p_keys, double p_duration, double p_time, int p_selected, int p_component) {
	keys = p_keys;
	duration = MAX(p_duration, 0.01);
	time = p_time;
	selected = p_selected;
	component = p_component;
	if (drag_key < 0) {
		_update_range(); // Frozen while a key is dragged, so it doesn't slide under the cursor.
	}
	queue_redraw();
}

void StudioKimyaCurveView::set_callbacks(const Callable &p_select, const Callable &p_seek, const Callable &p_move) {
	select_callback = p_select;
	seek_callback = p_seek;
	move_callback = p_move;
}

void StudioKimyaCurveView::_notification(int p_what) {
	if (p_what != NOTIFICATION_DRAW) {
		return;
	}
	const Size2 size = get_size();
	draw_rect(Rect2(Point2(), size), Color(0.08, 0.09, 0.11));
	// One grid line per second.
	for (int s = 1; s < int(duration); s++) {
		const real_t x = _point(s, 0).x;
		draw_line(Vector2(x, 0), Vector2(x, size.y), Color(1, 1, 1, 0.06));
	}
	if (value_min < 0.0 && value_max > 0.0) {
		const real_t y = _point(0, 0).y;
		draw_line(Vector2(0, y), Vector2(size.x, y), Color(1, 1, 1, 0.12));
	}
	const int count = _component_count();
	const int samples = MAX(2, int(size.x / 3));
	for (int c = 0; c < count; c++) {
		if (component >= 0 && component != c) {
			continue;
		}
		const Color color = count == 1 ? Color(1.0, 0.8, 0.35) : COMPONENT_COLORS[MIN(c, 3)];
		Vector<Vector2> points;
		for (int s = 0; s <= samples; s++) {
			const double t = duration * s / samples;
			Vector<double> v;
			_number_comps(StudioKimyaGraph::sample_curve(keys, t), v);
			points.push_back(_point(t, c < v.size() ? v[c] : 0.0));
		}
		draw_polyline(points, color, 1.5 * EDSCALE, true);
		for (int k = 0; k < keys.size(); k++) {
			const Vector2 p = _point(double(Dictionary(keys[k]).get("t", 0.0)), _key_component(k, c));
			const real_t r = (k == selected ? 6 : 4.5) * EDSCALE;
			const Vector<Vector2> diamond = { p + Vector2(0, -r), p + Vector2(r, 0), p + Vector2(0, r), p + Vector2(-r, 0) };
			draw_colored_polygon(diamond, k == selected ? Color(1, 1, 1) : color);
		}
	}
	const real_t x = _point(time, 0).x;
	draw_line(Vector2(x, 0), Vector2(x, size.y), Color(1.0, 0.35, 0.35), 1.5 * EDSCALE);
	if (keys.is_empty()) {
		const Ref<Font> font = get_theme_font(SNAME("font"), SNAME("Label"));
		draw_string(font, Vector2(8, 20) * EDSCALE, TTR("No keys. Turn on a parameter's key button in the inspector."), HORIZONTAL_ALIGNMENT_LEFT, -1, get_theme_font_size(SNAME("font_size"), SNAME("Label")), Color(1, 1, 1, 0.5));
	}
}

void StudioKimyaCurveView::gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid() && button->get_button_index() == MouseButton::LEFT) {
		if (!button->is_pressed()) {
			drag_key = -1;
			_update_range();
			queue_redraw();
			accept_event();
			return;
		}
		const Vector2 position = button->get_position();
		int hit = -1;
		int hit_component = 0;
		real_t best = 8 * EDSCALE;
		const int count = _component_count();
		for (int k = 0; k < keys.size(); k++) {
			for (int c = 0; c < count; c++) {
				if (component >= 0 && component != c) {
					continue;
				}
				const real_t d = _point(double(Dictionary(keys[k]).get("t", 0.0)), _key_component(k, c)).distance_to(position);
				if (d < best) {
					best = d;
					hit = k;
					hit_component = c;
				}
			}
		}
		if (hit >= 0) {
			drag_key = hit;
			drag_component = hit_component;
			if (select_callback.is_valid()) {
				select_callback.call(hit);
			}
		} else if (seek_callback.is_valid()) {
			seek_callback.call(CLAMP(position.x / MAX(get_size().x, real_t(1)) * duration, 0.0, duration));
		}
		accept_event();
		return;
	}
	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid() && drag_key >= 0 && drag_key < keys.size() && move_callback.is_valid()) {
		const Size2 size = get_size();
		const double t = CLAMP(motion->get_position().x / MAX(size.x, real_t(1)) * duration, 0.0, duration);
		const double value = value_min + (size.y - motion->get_position().y) / MAX(size.y, real_t(1)) * (value_max - value_min);
		move_callback.call(drag_key, t, drag_component, value);
		accept_event();
	}
}

StudioKimyaCurveView::StudioKimyaCurveView() {
	set_custom_minimum_size(Size2(0, 140) * EDSCALE);
	set_v_size_flags(SIZE_EXPAND_FILL);
	set_clip_contents(true);
	set_focus_mode(FOCUS_CLICK);
}

// ---------------------------------------------------------------------------------------------
// Shots.

void StudioKimyaNodesPage::_refresh_project() {
	String error;
	const Dictionary output = StudioKimyaProject::read_output(error);
	fps = MAX(1.0, double(output.get("fps", 12)));
	viewer_frame->set_ratio(MAX(double(output.get("width", 1920)), 1.0) / MAX(double(output.get("height", 1080)), 1.0));
	time = Math::floor(time * fps + 1e-6) / fps;
	_update_time_ui();
}

void StudioKimyaNodesPage::_refresh_shot_list() {
	PackedStringArray paths = StudioKimyaGraph::list_shots();
	if (!shot_path.is_empty() && !paths.has(shot_path)) {
		paths.push_back(shot_path); // A new shot that isn't saved yet.
	}
	shot_option->clear();
	for (int i = 0; i < paths.size(); i++) {
		const bool unsaved = paths[i] == shot_path && dirty;
		shot_option->add_item(paths[i].get_file().get_basename() + (unsaved ? " *" : ""));
		shot_option->set_item_metadata(i, paths[i]);
		if (paths[i] == shot_path) {
			shot_option->select(i);
		}
	}
	if (shot.is_empty() && !paths.is_empty()) {
		_load_shot(paths[0]);
	} else if (paths.is_empty()) {
		status_label->set_text(TTR("No shots yet. Press + New Shot."));
	}
}

void StudioKimyaNodesPage::_shot_selected(int p_index) {
	const String path = shot_option->get_item_metadata(p_index);
	if (path == shot_path) {
		return;
	}
	if (dirty) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("%s has unsaved edits. Save All (Ctrl+S) first, then switch shots."), shot_path));
		_refresh_shot_list();
		return;
	}
	_load_shot(path);
}

void StudioKimyaNodesPage::_load_shot(const String &p_path) {
	String error;
	const Dictionary loaded = StudioKimyaGraph::read_shot(p_path, error);
	if (loaded.is_empty()) {
		status_label->set_text(error);
		EditorNode::get_singleton()->show_warning(error);
		return;
	}
	shot = loaded;
	shot_path = p_path;
	dirty = false;
	selected_id = String();
	selected_key = -1;
	curve_param = String();
	playing = false;
	time = 0.0;
	play_clock = 0.0;
	duration_spin->set_value_no_signal(shot["duration"]);
	_graph_changed();
	viewport->frame_prop();
	_refresh_shot_list();
	_update_time_ui();
	if (dirty_callback.is_valid()) {
		dirty_callback.call();
	}
}

void StudioKimyaNodesPage::_new_shot() {
	if (dirty) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("%s has unsaved edits. Save All (Ctrl+S) first, then make a new shot."), shot_path));
		return;
	}
	const String prefix = (installment_id.is_empty() ? String("shot") : installment_id + "_shot") + "_";
	int n = 1;
	while (FileAccess::exists(StudioKimyaGraph::path_for_id(prefix + itos(n).pad_zeros(2)))) {
		n++;
	}
	const String id = prefix + itos(n).pad_zeros(2);
	shot = StudioKimyaGraph::default_shot(id, vformat("Shot %s", itos(n).pad_zeros(2)));
	shot_path = StudioKimyaGraph::path_for_id(id);
	selected_id = String();
	selected_key = -1;
	curve_param = String();
	time = 0.0;
	play_clock = 0.0;
	playing = false;
	duration_spin->set_value_no_signal(shot["duration"]);
	_set_dirty();
	_graph_changed();
	_refresh_shot_list();
	_update_time_ui();
}

bool StudioKimyaNodesPage::_save_shot(String &r_summary) {
	if (shot.is_empty()) {
		return true;
	}
	const String error = StudioKimyaGraph::write_shot(shot_path, shot);
	if (!error.is_empty()) {
		EditorNode::get_singleton()->show_warning(error);
		return false;
	}
	dirty = false;
	r_summary = vformat(TTR("Saved %s."), shot_path);
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(shot_path);
	}
	_refresh_shot_list();
	if (dirty_callback.is_valid()) {
		dirty_callback.call();
	}
	return true;
}

bool StudioKimyaNodesPage::save_if_dirty(String &r_summary) {
	return !dirty || _save_shot(r_summary);
}

void StudioKimyaNodesPage::_save_pressed() {
	String summary;
	if (!shot.is_empty() && _save_shot(summary)) {
		StudioUiFx::show_toast(this, summary, StudioUiFx::TOAST_SUCCESS);
	}
}

void StudioKimyaNodesPage::_set_dirty() {
	const bool was_dirty = dirty;
	dirty = true;
	if (!was_dirty) {
		_refresh_shot_list();
		if (dirty_callback.is_valid()) {
			dirty_callback.call();
		}
	}
}

void StudioKimyaNodesPage::_duration_changed(double p_value) {
	if (shot.is_empty()) {
		return;
	}
	shot["duration"] = p_value;
	_set_dirty();
	_seek(MIN(time, p_value));
}

// ---------------------------------------------------------------------------------------------
// Graph.

Dictionary StudioKimyaNodesPage::_node(const String &p_id) const {
	return StudioKimyaGraph::find_node(shot, p_id);
}

void StudioKimyaNodesPage::_add_node(int p_type_index) {
	const PackedStringArray types = StudioKimyaGraph::get_node_types();
	if (shot.is_empty() || p_type_index < 0 || p_type_index >= types.size()) {
		if (shot.is_empty()) {
			EditorNode::get_singleton()->show_warning(TTR("Make or open a shot first (+ New Shot)."));
		}
		return;
	}
	const String type = types[p_type_index];
	const String id = StudioKimyaGraph::make_node_id(shot, type);
	Dictionary node = StudioKimyaGraph::default_node(type, id);
	node["position"] = _pair(Math::round(add_position.x), Math::round(add_position.y));
	Array nodes = shot["nodes"];
	nodes.push_back(node);
	// A new source goes into the first free Merge input, so it shows in the viewer at once.
	if (StudioKimyaGraph::has_output(type) && type != "merge") {
		bool connected = false;
		for (int i = 0; i < nodes.size() && !connected; i++) {
			const Dictionary other = nodes[i];
			if (String(other["type"]) != "merge") {
				continue;
			}
			for (int port = 0; port < StudioKimyaGraph::get_input_count("merge") && !connected; port++) {
				if (StudioKimyaGraph::input_of(shot, other["id"], port).is_empty()) {
					connected = StudioKimyaGraph::connect_nodes(shot, id, other["id"], port);
				}
			}
		}
	}
	selected_id = id;
	selected_key = -1;
	curve_param = String();
	_set_dirty();
	_graph_changed();
}

// The toolbar's + Add Node places the new node in the middle of the visible graph.
void StudioKimyaNodesPage::_add_menu_about_to_popup() {
	add_position = (graph->get_scroll_offset() + graph->get_size() * 0.5) / graph->get_zoom() / EDSCALE;
}

void StudioKimyaNodesPage::_graph_popup_request(const Vector2 &p_position) {
	add_position = (p_position + graph->get_scroll_offset()) / graph->get_zoom() / EDSCALE;
	graph_menu->set_position(graph->get_screen_position() + p_position);
	graph_menu->reset_size();
	graph_menu->popup();
}

String StudioKimyaNodesPage::_node_summary(const Dictionary &p_node) const {
	const Dictionary params = p_node.get("params", Dictionary());
	const String type = p_node.get("type", String());
	String summary;
	if (type == "asset") {
		const String kind = params.get("asset_kind", "prop");
		summary = kind == "tile" ? vformat("%s [%d, %d]", String(params.get("tileset_id", "")), int(params.get("tile_column", 0)), int(params.get("tile_row", 0))) : String(params.get("source", "")).get_file();
	} else if (type == "character") {
		summary = params.get("character_id", String());
	} else if (type == "light") {
		const String preset = params.get("preset", String());
		summary = String(params.get("light_type", "")) + (preset.is_empty() ? String() : " / " + preset);
	} else if (type == "camera") {
		summary = vformat(TTR("FOV %d"), int(params.get("fov", 40)));
	} else if (type == "puppet") {
		summary = params.get("puppet_id", String());
	} else if (type == "text3d" || type == "subtitle" || type == "dialogue_box") {
		const Array cues = params.get("cues", Array());
		summary = cues.is_empty() ? String(params.get("text", "")).replace("\n", " ").left(24) : vformat(TTR("%d cues"), cues.size());
	} else if (type == "balloon") {
		summary = params.get("balloon_id", String());
	} else if (type == "render") {
		summary = TTR("Output");
	}
	if (int(p_node.get("animate_on_n", 1)) > 1) {
		summary += vformat(TTR(" (on %ds)"), int(p_node["animate_on_n"]));
	}
	return summary.is_empty() ? String(" ") : summary;
}

void StudioKimyaNodesPage::_rebuild_graph() {
	graph->clear_connections();
	for (int i = graph->get_child_count() - 1; i >= 0; i--) {
		if (GraphNode *old = Object::cast_to<GraphNode>(graph->get_child(i))) {
			graph->remove_child(old); // Removed first so a new node can take its name at once.
			old->queue_free();
		}
	}
	if (shot.is_empty()) {
		return;
	}
	const Array nodes = shot["nodes"];
	for (int i = 0; i < nodes.size(); i++) {
		const Dictionary node = nodes[i];
		const String id = node["id"];
		const String type = node["type"];
		GraphNode *graph_node = memnew(GraphNode);
		graph_node->set_name(id);
		graph_node->set_title(vformat("%s  (%s)", String(node.get("name", id)), StudioKimyaGraph::get_type_label(type)));
		const Array position = node["position"];
		graph_node->set_position_offset(Vector2(position[0], position[1]) * EDSCALE);
		const int inputs = StudioKimyaGraph::get_input_count(type);
		const int rows = MAX(1, inputs);
		for (int r = 0; r < rows; r++) {
			Label *label = memnew(Label);
			label->set_text(type == "merge" ? vformat(TTR("In %d"), r + 1) + (r == 0 ? "   " + TTR("Out") : String()) : _node_summary(node));
			graph_node->add_child(label);
		}
		const Color color = type == "render" ? Color(1.0, 0.55, 0.4) : Color(0.55, 0.8, 1.0);
		for (int r = 0; r < rows; r++) {
			graph_node->set_slot(r, r < inputs, 0, color, r == 0 && StudioKimyaGraph::has_output(type), 0, color);
		}
		graph_node->connect(SNAME("dragged"), callable_mp(this, &StudioKimyaNodesPage::_node_dragged).bind(id));
		graph->add_child(graph_node);
		if (id == selected_id) {
			graph_node->set_selected(true);
		}
	}
	const Array links = shot["connections"];
	for (int i = 0; i < links.size(); i++) {
		const Dictionary connection = links[i];
		graph->connect_node(String(connection["from"]), 0, String(connection["to"]), int(connection["to_port"]));
	}
}

void StudioKimyaNodesPage::_connection_request(const String &p_from, int p_from_port, const String &p_to, int p_to_port) {
	if (!StudioKimyaGraph::connect_nodes(shot, p_from, p_to, p_to_port)) {
		status_label->set_text(TTR("That connection would make a loop."));
		return;
	}
	_set_dirty();
	_graph_changed();
}

void StudioKimyaNodesPage::_disconnection_request(const String &p_from, int p_from_port, const String &p_to, int p_to_port) {
	StudioKimyaGraph::disconnect_input(shot, p_to, p_to_port);
	_set_dirty();
	_graph_changed();
}

void StudioKimyaNodesPage::_node_selected(Object *p_node) {
	if (GraphNode *graph_node = Object::cast_to<GraphNode>(p_node)) {
		_select(graph_node->get_name());
	}
}

void StudioKimyaNodesPage::_node_dragged(const Vector2 &p_from, const Vector2 &p_to, const String &p_id) {
	Dictionary node = _node(p_id);
	if (!node.is_empty()) {
		node["position"] = _pair(Math::round(p_to.x / EDSCALE), Math::round(p_to.y / EDSCALE));
		_set_dirty();
	}
}

void StudioKimyaNodesPage::_delete_nodes_request(const TypedArray<StringName> &p_nodes) {
	for (int i = 0; i < p_nodes.size(); i++) {
		const String id = p_nodes[i];
		StudioKimyaGraph::remove_node(shot, id);
		if (id == selected_id) {
			selected_id = String();
		}
	}
	if (!p_nodes.is_empty()) {
		_set_dirty();
		_graph_changed();
	}
}

void StudioKimyaNodesPage::_select(const String &p_id) {
	if (p_id == selected_id) {
		return;
	}
	selected_id = p_id;
	selected_key = -1;
	curve_param = String();
	_queue_inspector();
	_refresh_curves();
}

void StudioKimyaNodesPage::_graph_changed() {
	_rebuild_graph();
	_rebuild_scene();
	_queue_inspector();
	_refresh_curves();
}

// ---------------------------------------------------------------------------------------------
// Live scene and time.

void StudioKimyaNodesPage::_rebuild_scene() {
	StudioKimyaGraph::Build fresh;
	if (!shot.is_empty()) {
		fresh = StudioKimyaGraph::build(shot);
	}
	live = StudioKimyaGraph::Build(); // Drop the old pointers before the viewport frees the old tree.
	viewport->set_prop(fresh.root);
	live = fresh;
	bool has_light = false;
	for (const KeyValue<String, Vector<Node3D *>> &E : live.nodes) {
		has_light = has_light || String(_node(E.key).get("type", String())) == "light";
	}
	viewport->set_default_sun_enabled(!has_light);
	if (live.environment.is_valid()) {
		viewport->set_environment_override(live.environment);
	} else {
		viewport->clear_environment_override();
	}
	const String problems = String(" | ").join(live.problems);
	status_label->set_text(shot.is_empty() ? TTR("No shot open. Press + New Shot.") : problems);
	status_label->set_tooltip_text(String("\n").join(live.problems));
	_apply_time();
}

void StudioKimyaNodesPage::_apply_time() {
	if (live.root) {
		StudioKimyaGraph::apply(shot, live, time, fps);
	}
	if (camera_view_button->is_pressed() && live.camera && live.camera->is_inside_tree()) {
		viewport->set_camera_override(live.camera->get_global_transform(), live.camera->get_fov());
	} else if (viewport->is_camera_overridden()) {
		viewport->clear_camera_override();
	}
}

void StudioKimyaNodesPage::_seek(double p_time) {
	const double duration = shot.is_empty() ? 0.0 : double(shot["duration"]);
	time = CLAMP(Math::floor(p_time * fps + 1e-6) / fps, 0.0, duration);
	play_clock = time;
	_apply_time();
	_update_time_ui();
	_refresh_key_buttons();
	_refresh_curves();
	if (!playing) {
		_queue_inspector(); // Fields show the values at the new time.
	}
}

void StudioKimyaNodesPage::_play_pressed() {
	if (shot.is_empty()) {
		return;
	}
	playing = !playing;
	play_clock = time;
	play_button->set_text(playing ? TTR("Pause") : TTR("Play"));
	if (!playing) {
		_queue_inspector();
		_refresh_curves();
	}
}

void StudioKimyaNodesPage::_stop_pressed() {
	playing = false;
	play_button->set_text(TTR("Play"));
	_seek(0.0);
}

void StudioKimyaNodesPage::_scrubber_changed(double p_value) {
	_seek(p_value);
}

void StudioKimyaNodesPage::_update_time_ui() {
	const double duration = shot.is_empty() ? 0.0 : double(shot["duration"]);
	scrubber->set_max(MAX(duration, 0.01));
	scrubber->set_step(1.0 / fps);
	scrubber->set_value_no_signal(time);
	const int frame = int(Math::floor(time * fps + 1e-6));
	const int frames = int(Math::floor(duration * fps + 1e-6));
	time_label->set_text(vformat(TTR("Frame %d / %d  |  %.2f s / %.2f s  |  %d fps"), frame, frames, time, duration, int(fps)));
}

void StudioKimyaNodesPage::_camera_view_toggled(bool p_pressed) {
	_apply_time();
}

// ---------------------------------------------------------------------------------------------
// Inspector.

void StudioKimyaNodesPage::_queue_inspector() {
	if (!inspector_queued) {
		inspector_queued = true;
		callable_mp(this, &StudioKimyaNodesPage::_rebuild_inspector).call_deferred();
	}
}

static Label *_heading(Control *p_parent, const String &p_text) {
	Label *label = memnew(Label);
	label->set_text(p_text);
	label->add_theme_color_override(SceneStringName(font_color), Color(0.75, 0.85, 1.0));
	p_parent->add_child(memnew(HSeparator));
	p_parent->add_child(label);
	return label;
}

void StudioKimyaNodesPage::_rebuild_inspector() {
	inspector_queued = false;
	key_buttons.clear();
	for (int i = inspector->get_child_count() - 1; i >= 0; i--) {
		Node *child = inspector->get_child(i);
		inspector->remove_child(child);
		child->queue_free();
	}
	const Dictionary node = _node(selected_id);
	if (node.is_empty()) {
		Label *hint = memnew(Label);
		hint->set_text(shot.is_empty() ? TTR("Make or open a shot.") : TTR("Select a node in the graph to edit it. Right-click the graph to add one."));
		hint->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
		inspector->add_child(hint);
		return;
	}
	const String type = node["type"];
	Label *title = memnew(Label);
	title->set_text(vformat("%s: %s", StudioKimyaGraph::get_type_label(type), selected_id));
	inspector->add_child(title);
	_add_field(inspector, "node", "name", node["name"], node, node, false);
	_add_field(inspector, "node", "animate_on_n", node["animate_on_n"], node, node, false);

	const Dictionary params = node["params"];
	if (!params.is_empty()) {
		_heading(inspector, TTR("Parameters"));
	}
	const Array keys = params.keys();
	for (int i = 0; i < keys.size(); i++) {
		const String key = keys[i];
		if (key == "moves" || key == "cues") {
			continue;
		}
		_add_field(inspector, "param", key, _base_value(node, key), node, params, StudioKimyaGraph::is_animatable_param(key, params[key]));
	}

	if (type == "puppet") {
		Button *edit_rig = memnew(Button);
		edit_rig->set_text(TTR("Edit Rig..."));
		edit_rig->set_tooltip_text(TTR("Open the Puppet Rig Editor: import the part PNGs, set parents and pivots, save puppet.json."));
		edit_rig->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaNodesPage::_edit_rig_pressed));
		inspector->add_child(edit_rig);
	}
	if (type == "text3d" || type == "subtitle") {
		_heading(inspector, TTR("Cues"));
		const Array cues = params.get("cues", Array());
		Label *summary = memnew(Label);
		summary->set_text(cues.is_empty() ? TTR("No cues: the Text parameter is shown.") : vformat(TTR("%d cue(s), %s s to %s s. They replace the Text parameter."), cues.size(), String::num(Dictionary(cues[0]).get("start", 0.0), 2), String::num(Dictionary(cues[cues.size() - 1]).get("end", 0.0), 2)));
		summary->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
		inspector->add_child(summary);
		HBoxContainer *cue_buttons = memnew(HBoxContainer);
		inspector->add_child(cue_buttons);
		Button *import_button = memnew(Button);
		import_button->set_text(TTR("Import .srt / .lrc..."));
		import_button->set_tooltip_text(type == "text3d" ? TTR("Timed lines become cues, and each cue gets Typewriter keys (0 at its start, 1 shortly after).") : TTR("Timed lines become the subtitle's cues."));
		import_button->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaNodesPage::_import_lyrics_pressed));
		cue_buttons->add_child(import_button);
		Button *clear = memnew(Button);
		clear->set_text(TTR("Clear Cues"));
		clear->set_disabled(cues.is_empty());
		clear->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaNodesPage::_clear_cues));
		cue_buttons->add_child(clear);
	}

	if (type == "camera") {
		_heading(inspector, TTR("Camera Moves"));
		const Array moves = params.get("moves", Array());
		for (int m = 0; m < moves.size(); m++) {
			const Dictionary move = moves[m];
			HBoxContainer *header = memnew(HBoxContainer);
			inspector->add_child(header);
			Label *label = memnew(Label);
			label->set_text(vformat(TTR("Move %d"), m + 1));
			label->set_h_size_flags(SIZE_EXPAND_FILL);
			header->add_child(label);
			Button *remove = memnew(Button);
			remove->set_text(TTR("Remove"));
			StudioUI::style_delete_button(remove);
			remove->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaNodesPage::_remove_camera_move).bind(m));
			header->add_child(remove);
			const Array move_keys = move.keys();
			for (int k = 0; k < move_keys.size(); k++) {
				_add_field(inspector, "move:" + itos(m), move_keys[k], move[move_keys[k]], node, move, false);
			}
		}
		Button *add_move = memnew(Button);
		add_move->set_text(TTR("+ Add Move (from the viewer camera)"));
		add_move->set_tooltip_text(TTR("A Camera Director move starting now: the camera slides from where it is to the viewer's current view."));
		add_move->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaNodesPage::_add_camera_move));
		inspector->add_child(add_move);
	}

	if (type != "merge" && type != "render") {
		_heading(inspector, TTR("Modifiers"));
		const Array modifiers = node["modifiers"];
		for (int m = 0; m < modifiers.size(); m++) {
			const Dictionary modifier = modifiers[m];
			HBoxContainer *header = memnew(HBoxContainer);
			inspector->add_child(header);
			Label *label = memnew(Label);
			label->set_text(String(modifier["type"]).capitalize());
			label->set_h_size_flags(SIZE_EXPAND_FILL);
			header->add_child(label);
			Button *remove = memnew(Button);
			remove->set_text(TTR("Remove"));
			StudioUI::style_delete_button(remove);
			remove->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaNodesPage::_remove_modifier).bind(m));
			header->add_child(remove);
			const Array modifier_keys = modifier.keys();
			for (int k = 0; k < modifier_keys.size(); k++) {
				if (String(modifier_keys[k]) != "type") {
					_add_field(inspector, "mod:" + itos(m), modifier_keys[k], modifier[modifier_keys[k]], node, modifier, false);
				}
			}
			if (String(modifier["type"]) == "expression") {
				Label *hint = memnew(Label);
				hint->set_text(TTR("Variables: t, frame, fps, duration, value, i (component). Functions: sin, cos, abs, min, max, clamp, lerp, noise, ..."));
				hint->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
				hint->add_theme_color_override(SceneStringName(font_color), Color(1, 1, 1, 0.55));
				inspector->add_child(hint);
			}
		}
		MenuButton *add_modifier = memnew(MenuButton);
		add_modifier->set_text(TTR("+ Add Modifier"));
		add_modifier->set_flat(false);
		const PackedStringArray modifier_types = StudioKimyaGraph::get_modifier_types();
		for (int i = 0; i < modifier_types.size(); i++) {
			add_modifier->get_popup()->add_item(modifier_types[i].capitalize(), i);
		}
		add_modifier->get_popup()->connect("id_pressed", callable_mp(this, &StudioKimyaNodesPage::_add_modifier));
		inspector->add_child(add_modifier);
	}
	if (type == "render") {
		Label *hint = memnew(Label);
		hint->set_text(TTR("The scene connected here is what the viewer shows and Deliver renders. The first Camera upstream is the render camera."));
		hint->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
		inspector->add_child(hint);
	}
}

PackedStringArray StudioKimyaNodesPage::_choices_for(const String &p_key, const Dictionary &p_node, const Dictionary &p_owner) const {
	PackedStringArray choices = StudioKimyaGraph::get_param_choices(p_key);
	const bool modifier_field = p_owner.has("enabled") && p_owner.has("param"); // A modifier's own fields.
	if (p_key == "source") {
		choices.push_back("");
		if (String(p_owner.get("asset_kind", "prop")) == "scene") {
			if (DirAccess::dir_exists_absolute("res://scenes")) {
				PackedStringArray files = DirAccess::get_files_at("res://scenes");
				files.sort();
				for (const String &file : files) {
					if (file.get_extension().to_lower() == "json") {
						choices.push_back(String("res://scenes").path_join(file));
					}
				}
			}
		} else {
			choices.append_array(StudioPropBuilder::list_prop_files());
		}
	} else if (p_key == "character_id") {
		choices.push_back("");
		const Array ids = StudioScene3D::load_characters().keys();
		for (int i = 0; i < ids.size(); i++) {
			choices.push_back(ids[i]);
		}
	} else if (p_key == "animation") {
		choices.push_back("idle");
		choices.push_back("walk");
		const Variant record = StudioScene3D::load_characters().get(p_owner.get("character_id", String()), Variant());
		if (record.get_type() == Variant::DICTIONARY) {
			for (const char *list_key : { "animations", "rpg_animations" }) {
				const Variant list = Dictionary(record).get(list_key, Array());
				if (list.get_type() != Variant::ARRAY) {
					continue;
				}
				for (int i = 0; i < Array(list).size(); i++) {
					const String name = Array(list)[i].get_type() == Variant::DICTIONARY ? String(Dictionary(Array(list)[i]).get("name", "")) : String();
					if (!name.is_empty() && !choices.has(name)) {
						choices.push_back(name);
					}
				}
			}
		}
	} else if (p_key == "tileset_id") {
		choices.push_back("");
		const Array tilesets = StudioTiles::load_tilesets();
		for (int i = 0; i < tilesets.size(); i++) {
			choices.push_back(Dictionary(tilesets[i]).get("id", String()));
		}
	} else if (p_key == "preset") {
		choices.push_back("");
		const Array presets = StudioLightingPresets::list();
		for (int i = 0; i < presets.size(); i++) {
			choices.push_back(Dictionary(presets[i]).get("id", String()));
		}
	} else if (p_key == "puppet_id") {
		choices.push_back("");
		choices.append_array(StudioKimyaPuppet::list_puppets());
	} else if (p_key == "font" && !modifier_field) {
		choices.push_back("");
		choices.append_array(StudioKimyaText::list_fonts());
	} else if (p_key == "style" && String(p_node.get("type", "")) == "dialogue_box") {
		choices.push_back(StudioDialogueBoxes::DEFAULT_ID);
		const PackedStringArray ids = StudioDialogueBoxes::list_ids();
		for (const String &id : ids) {
			if (!choices.has(id)) {
				choices.push_back(id);
			}
		}
	} else if (p_key == "balloon_id") {
		choices.push_back("");
		choices.append_array(StudioDatabasePage::list_ids(StudioDatabasePage::REG_BALLOONS));
	} else if (p_key == "target" && (modifier_field || String(p_node.get("type", "")) == "balloon")) {
		choices.push_back("");
		const Array nodes = shot["nodes"];
		for (int i = 0; i < nodes.size(); i++) {
			const String id = Dictionary(nodes[i])["id"];
			if (id != selected_id) {
				choices.push_back(id);
			}
		}
	} else if (p_key == "param" && modifier_field) {
		const Dictionary params = p_node["params"];
		const Array keys = params.keys();
		for (int i = 0; i < keys.size(); i++) {
			if (StudioKimyaGraph::is_animatable_param(keys[i], params[keys[i]])) {
				choices.push_back(keys[i]);
			}
		}
	}
	const Variant current = p_owner.get(p_key, Variant());
	if (!choices.is_empty() && current.get_type() == Variant::STRING && !choices.has(current)) {
		choices.push_back(current); // Never lose a value that isn't offered (a missing file, an old ID).
	}
	return choices;
}

Variant StudioKimyaNodesPage::_base_value(const Dictionary &p_node, const String &p_param) const {
	const Dictionary keyframes = p_node.get("keyframes", Dictionary());
	const Variant keys = keyframes.get(p_param, Variant());
	if (keys.get_type() == Variant::ARRAY && !Array(keys).is_empty()) {
		return StudioKimyaGraph::sample_curve(keys, time); // The curve without its modifiers, so edits don't bake them in.
	}
	return Dictionary(p_node.get("params", Dictionary())).get(p_param, Variant());
}

Variant StudioKimyaNodesPage::_scope_value(const String &p_scope, const String &p_key) const {
	const Dictionary node = _node(selected_id);
	if (node.is_empty()) {
		return Variant();
	}
	if (p_scope == "node") {
		return node.get(p_key, Variant());
	} else if (p_scope == "param") {
		return _base_value(node, p_key);
	}
	const int index = p_scope.get_slicec(':', 1).to_int();
	const Array list = p_scope.begins_with("mod:") ? Array(node["modifiers"]) : Array(Dictionary(node["params"]).get("moves", Array()));
	return index >= 0 && index < list.size() ? Dictionary(list[index]).get(p_key, Variant()) : Variant();
}

void StudioKimyaNodesPage::_add_field(Control *p_parent, const String &p_scope, const String &p_key, const Variant &p_value, const Dictionary &p_node, const Dictionary &p_owner, bool p_keyable) {
	HBoxContainer *row = memnew(HBoxContainer);
	p_parent->add_child(row);
	Label *label = memnew(Label);
	label->set_text(p_key == "animate_on_n" ? TTR("Animate on Ns") : p_key.capitalize());
	label->set_custom_minimum_size(Size2(110, 0) * EDSCALE);
	label->set_clip_text(true);
	label->set_tooltip_text(p_key);
	label->set_mouse_filter(MOUSE_FILTER_PASS);
	if (p_keyable && StudioKimyaGraph::has_keys(p_node, p_key)) {
		label->add_theme_color_override(SceneStringName(font_color), Color(1.0, 0.8, 0.35)); // Keyed.
	}
	row->add_child(label);

	const PackedStringArray choices = _choices_for(p_key, p_node, p_owner);
	Vector<double> comps;
	if (!choices.is_empty()) {
		OptionButton *option = memnew(OptionButton);
		option->set_h_size_flags(SIZE_EXPAND_FILL);
		option->set_clip_text(true);
		for (int i = 0; i < choices.size(); i++) {
			option->add_item(choices[i].is_empty() ? TTR("(none)") : choices[i]);
			option->set_item_metadata(i, choices[i]);
			if (choices[i] == String(p_value)) {
				option->select(i);
			}
		}
		option->connect(SceneStringName(item_selected), callable_mp(this, &StudioKimyaNodesPage::_field_choice).bind(option, p_scope, p_key));
		row->add_child(option);
	} else if (p_value.get_type() == Variant::BOOL) {
		CheckBox *check = memnew(CheckBox);
		check->set_pressed_no_signal(p_value);
		check->connect(SceneStringName(toggled), callable_mp(this, &StudioKimyaNodesPage::_field_bool).bind(p_scope, p_key));
		row->add_child(check);
	} else if (p_value.get_type() == Variant::STRING) {
		LineEdit *edit = memnew(LineEdit);
		edit->set_text(p_value);
		edit->set_h_size_flags(SIZE_EXPAND_FILL);
		edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioKimyaNodesPage::_field_text).bind(p_scope, p_key));
		row->add_child(edit);
	} else if ((p_key == "color" || p_key.ends_with("_color")) && _number_comps(p_value, comps) && comps.size() >= 3) {
		ColorPickerButton *picker = memnew(ColorPickerButton);
		picker->set_pick_color(_variant_color(p_value));
		picker->set_edit_alpha(true);
		picker->set_h_size_flags(SIZE_EXPAND_FILL);
		picker->connect("color_changed", callable_mp(this, &StudioKimyaNodesPage::_field_color).bind(p_scope, p_key));
		row->add_child(picker);
	} else if (_number_comps(p_value, comps)) {
		for (int c = 0; c < comps.size(); c++) {
			SpinBox *spin = memnew(SpinBox);
			spin->set_min(p_key == "animate_on_n" ? 1 : (p_key == "component" || p_key == "frame" ? -1 : -100000));
			spin->set_max(p_key == "animate_on_n" ? 12 : (p_key == "component" ? 3 : 100000));
			spin->set_step(_is_int_key(p_key) ? 1.0 : 0.01);
			spin->set_value_no_signal(comps[c]);
			spin->set_h_size_flags(SIZE_EXPAND_FILL);
			spin->set_custom_minimum_size(Size2(64, 0) * EDSCALE);
			if (comps.size() > 1) {
				spin->set_prefix(comps.size() == 4 ? COLOR_COMPONENT_NAMES[c] : (c < 3 ? COMPONENT_NAMES[c] : ""));
			}
			spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioKimyaNodesPage::_field_number).bind(p_scope, p_key, comps.size() > 1 ? c : -1));
			row->add_child(spin);
		}
	} else if ((p_key == "points" || p_key == "path_points") && p_value.get_type() == Variant::ARRAY) {
		// Path points as "x y z; x y z; ...".
		PackedStringArray parts;
		const Array points = p_value;
		for (int i = 0; i < points.size(); i++) {
			Vector<double> p;
			if (_number_comps(points[i], p) && p.size() >= 3) {
				parts.push_back(vformat("%s %s %s", String::num(p[0], 3), String::num(p[1], 3), String::num(p[2], 3)));
			}
		}
		LineEdit *edit = memnew(LineEdit);
		edit->set_text(String("; ").join(parts));
		edit->set_tooltip_text(TTR("Path points in metres: x y z; x y z; ..."));
		edit->set_h_size_flags(SIZE_EXPAND_FILL);
		edit->connect(SceneStringName(text_changed), callable_mp(this, &StudioKimyaNodesPage::_field_text).bind(p_scope, p_key));
		row->add_child(edit);
	} else {
		Label *value = memnew(Label);
		value->set_text(String(p_value));
		row->add_child(value);
	}

	if (p_keyable) {
		Button *key_button = memnew(Button);
		key_button->set_text(U"\u25C6"); // A diamond.
		key_button->set_toggle_mode(true);
		key_button->set_flat(true);
		key_button->set_tooltip_text(TTR("Key this value at the current time (off removes the key here)."));
		key_button->set_pressed_no_signal(StudioKimyaGraph::find_key(p_node, p_key, time) >= 0);
		key_button->connect(SceneStringName(toggled), callable_mp(this, &StudioKimyaNodesPage::_key_toggled).bind(p_key));
		row->add_child(key_button);
		key_buttons[p_key] = key_button;
	}
}

void StudioKimyaNodesPage::_field_number(double p_value, const String &p_scope, const String &p_key, int p_component) {
	const Variant current = _scope_value(p_scope, p_key);
	const Variant number = _is_int_key(p_key) ? Variant(int(Math::round(p_value))) : Variant(p_value);
	if (p_component >= 0 && current.get_type() == Variant::ARRAY) {
		Array array = Array(current).duplicate();
		if (p_component < array.size()) {
			array[p_component] = p_value;
		}
		_write_value(p_scope, p_key, array);
	} else {
		_write_value(p_scope, p_key, number);
	}
}

void StudioKimyaNodesPage::_field_bool(bool p_value, const String &p_scope, const String &p_key) {
	_write_value(p_scope, p_key, p_value);
}

void StudioKimyaNodesPage::_field_color(const Color &p_value, const String &p_scope, const String &p_key) {
	_write_value(p_scope, p_key, _color_array(p_value));
}

void StudioKimyaNodesPage::_field_text(const String &p_value, const String &p_scope, const String &p_key) {
	if (p_key != "points" && p_key != "path_points") {
		_write_value(p_scope, p_key, p_value);
		return;
	}
	Array points;
	const PackedStringArray parts = p_value.split(";", false);
	for (const String &part : parts) {
		const PackedStringArray numbers = part.split_spaces();
		if (numbers.size() >= 3 && numbers[0].is_valid_float() && numbers[1].is_valid_float() && numbers[2].is_valid_float()) {
			points.push_back(_vec_array(Vector3(numbers[0].to_float(), numbers[1].to_float(), numbers[2].to_float())));
		}
	}
	if (!points.is_empty()) {
		_write_value(p_scope, p_key, points);
	}
}

void StudioKimyaNodesPage::_field_choice(int p_index, Object *p_option, const String &p_scope, const String &p_key) {
	OptionButton *option = Object::cast_to<OptionButton>(p_option);
	if (option) {
		_write_value(p_scope, p_key, String(option->get_item_metadata(p_index)));
	}
}

void StudioKimyaNodesPage::_write_value(const String &p_scope, const String &p_key, const Variant &p_value) {
	Dictionary node = _node(selected_id);
	if (node.is_empty()) {
		return;
	}
	const String type = node["type"];
	bool rebuild = false;
	bool refresh_inspector = false;
	if (p_scope == "node") {
		node[p_key] = p_value;
		if (p_key == "name") {
			_rebuild_graph();
		}
	} else if (p_scope == "param") {
		Dictionary params = node["params"];
		const bool animatable = StudioKimyaGraph::is_animatable_param(p_key, params.get(p_key, p_value));
		if (animatable && (auto_key_button->is_pressed() || StudioKimyaGraph::has_keys(node, p_key))) {
			StudioKimyaGraph::set_key(node, p_key, time, p_value);
		} else {
			params[p_key] = p_value;
		}
		rebuild = !animatable;
		if (type == "light" && p_key == "preset") {
			// Applying a lighting preset copies its sun here (as Side Scroll does); its environment stays linked.
			const Dictionary preset = StudioLightingPresets::find(p_value);
			const Variant sun = preset.get("sun", Variant());
			if (sun.get_type() == Variant::DICTIONARY) {
				const Dictionary sun_values = sun;
				params["light_type"] = "directional";
				if (sun_values.has("rotation_deg")) {
					params["rotation_deg"] = Array(sun_values["rotation_deg"]).duplicate();
				}
				params["color"] = _color_array(_variant_color(sun_values.get("color", Variant())));
				params["energy"] = sun_values.get("energy", 1.0);
				params["shadow"] = sun_values.get("shadow_enabled", true);
			}
			refresh_inspector = true;
		}
		if (type == "puppet" && p_key == "puppet_id") {
			// The rig's parts become part.<name>.<channel> parameters (old parts' values and keys are kept).
			String error;
			StudioKimyaPuppet::sync_params(params, StudioKimyaPuppet::read_rig(p_value, error));
			refresh_inspector = true;
		}
		refresh_inspector = refresh_inspector || p_key == "asset_kind" || p_key == "character_id" || p_key == "light_type";
		if (rebuild) {
			_rebuild_graph(); // The node's summary line.
		}
	} else {
		const int index = p_scope.get_slicec(':', 1).to_int();
		Array list = p_scope.begins_with("mod:") ? Array(node["modifiers"]) : Array(Dictionary(node["params"]).get("moves", Array()));
		if (index < 0 || index >= list.size()) {
			return;
		}
		Dictionary item = list[index];
		item[p_key] = p_value;
		refresh_inspector = p_key == "type";
	}
	_set_dirty();
	if (rebuild) {
		_rebuild_scene();
	} else {
		_apply_time();
	}
	_refresh_key_buttons();
	_refresh_curves();
	if (refresh_inspector) {
		_queue_inspector();
	}
}

void StudioKimyaNodesPage::_key_toggled(bool p_pressed, const String &p_param) {
	Dictionary node = _node(selected_id);
	if (node.is_empty()) {
		return;
	}
	if (p_pressed) {
		StudioKimyaGraph::set_key(node, p_param, time, _base_value(node, p_param));
	} else {
		StudioKimyaGraph::remove_key(node, p_param, time);
	}
	curve_param = p_param;
	_set_dirty();
	_apply_time();
	_refresh_curves();
	_queue_inspector();
}

void StudioKimyaNodesPage::_refresh_key_buttons() {
	const Dictionary node = _node(selected_id);
	for (const KeyValue<String, Button *> &E : key_buttons) {
		E.value->set_pressed_no_signal(StudioKimyaGraph::find_key(node, E.key, time) >= 0);
	}
}

void StudioKimyaNodesPage::_add_modifier(int p_type_index) {
	Dictionary node = _node(selected_id);
	const PackedStringArray types = StudioKimyaGraph::get_modifier_types();
	if (node.is_empty() || p_type_index < 0 || p_type_index >= types.size()) {
		return;
	}
	const Dictionary params = node["params"];
	const String type = types[p_type_index];
	String param = params.has("position") ? "position" : String();
	if (type == "look_at") {
		param = "rotation_deg";
	}
	const Array keys = params.keys();
	for (int i = 0; i < keys.size() && param.is_empty(); i++) {
		if (StudioKimyaGraph::is_animatable_param(keys[i], params[keys[i]])) {
			param = keys[i];
		}
	}
	Array modifiers = node["modifiers"];
	modifiers.push_back(StudioKimyaGraph::default_modifier(type, param));
	_set_dirty();
	_apply_time();
	_queue_inspector();
}

void StudioKimyaNodesPage::_remove_modifier(int p_index) {
	Dictionary node = _node(selected_id);
	if (node.is_empty()) {
		return;
	}
	Array modifiers = node["modifiers"];
	if (p_index >= 0 && p_index < modifiers.size()) {
		modifiers.remove_at(p_index);
		_set_dirty();
		_apply_time();
		_queue_inspector();
	}
}

void StudioKimyaNodesPage::_add_camera_move() {
	Dictionary node = _node(selected_id);
	if (node.is_empty()) {
		return;
	}
	Dictionary params = node["params"];
	if (params.get("moves", Variant()).get_type() != Variant::ARRAY) {
		params["moves"] = Array();
	}
	Array moves = params["moves"];
	Dictionary move = StudioKimyaGraph::default_camera_move(time);
	const Transform3D view = viewport->get_camera_transform();
	const Vector3 euler = view.basis.get_euler();
	move["position"] = _vec_array(view.origin);
	move["rotation_deg"] = _vec_array(Vector3(Math::rad_to_deg(euler.x), Math::rad_to_deg(euler.y), Math::rad_to_deg(euler.z)));
	move["fov"] = viewport->get_camera() ? double(viewport->get_camera()->get_fov()) : 40.0;
	moves.push_back(move);
	_set_dirty();
	_apply_time();
	_queue_inspector();
}

void StudioKimyaNodesPage::_remove_camera_move(int p_index) {
	Dictionary node = _node(selected_id);
	if (node.is_empty()) {
		return;
	}
	Array moves = Dictionary(node["params"]).get("moves", Array());
	if (p_index >= 0 && p_index < moves.size()) {
		moves.remove_at(p_index);
		_set_dirty();
		_apply_time();
		_queue_inspector();
	}
}

// ---------------------------------------------------------------------------------------------
// Curves.

// Kimya Phase 3: puppet rigs and lyric / subtitle cues.

void StudioKimyaNodesPage::_edit_rig_pressed() {
	const Dictionary node = _node(selected_id);
	rig_editor->open(Dictionary(node.get("params", Dictionary())).get("puppet_id", String()));
}

void StudioKimyaNodesPage::_rig_saved(const String &p_puppet_id) {
	if (shot.is_empty()) {
		return;
	}
	// Every Puppet node on this rig gets the parameters of any new part; the scene picks up the new rig.
	String error;
	const Dictionary rig = StudioKimyaPuppet::read_rig(p_puppet_id, error);
	const Array nodes = shot["nodes"];
	bool changed = false;
	for (int i = 0; i < nodes.size(); i++) {
		Dictionary node = nodes[i];
		Dictionary params = node.get("params", Dictionary());
		if (String(node.get("type", "")) == "puppet" && String(params.get("puppet_id", "")) == p_puppet_id) {
			const int before = params.size();
			StudioKimyaPuppet::sync_params(params, rig);
			changed = changed || params.size() != before;
		}
	}
	if (changed) {
		_set_dirty();
	}
	_rebuild_scene();
	_queue_inspector();
	status_label->set_text(error.is_empty() ? vformat(TTR("Saved %s."), StudioKimyaPuppet::rig_path(p_puppet_id)) : error);
}

void StudioKimyaNodesPage::_import_lyrics_pressed() {
	lyrics_dialog->popup_file_dialog();
}

void StudioKimyaNodesPage::_lyrics_selected(const String &p_path) {
	Dictionary node = _node(selected_id);
	if (node.is_empty()) {
		return;
	}
	String error;
	const Array cues = StudioKimyaText::read_lyrics(p_path, error);
	if (!error.is_empty()) {
		status_label->set_text(error);
		return;
	}
	Dictionary params = node["params"];
	params["cues"] = cues;
	if (String(node["type"]) == "text3d") {
		StudioKimyaText::add_typewriter_keys(node, cues);
	}
	const double end = Dictionary(cues[cues.size() - 1]).get("end", 0.0);
	status_label->set_text(vformat(TTR("Imported %d cue(s) from %s.%s"), cues.size(), p_path.get_file(), end > double(shot.get("duration", 5.0)) ? vformat(TTR(" The last ends at %s s, after the shot's end."), String::num(end, 2)) : String()));
	_set_dirty();
	_rebuild_graph();
	_apply_time();
	_refresh_curves();
	_queue_inspector();
}

void StudioKimyaNodesPage::_clear_cues() {
	Dictionary node = _node(selected_id);
	if (node.is_empty()) {
		return;
	}
	Dictionary params = node["params"];
	params["cues"] = Array(); // Typewriter keys stay: delete them on the curve if unwanted.
	_set_dirty();
	_rebuild_graph();
	_apply_time();
	_queue_inspector();
}

void StudioKimyaNodesPage::_curves_toggled(bool p_pressed) {
	curve_drawer->set_visible(p_pressed);
	_refresh_curves();
}

Array StudioKimyaNodesPage::_curve_keys() const {
	const Dictionary keyframes = _node(selected_id).get("keyframes", Dictionary());
	const Variant keys = keyframes.get(curve_param, Variant());
	return keys.get_type() == Variant::ARRAY ? Array(keys) : Array();
}

void StudioKimyaNodesPage::_refresh_curves() {
	if (!curve_drawer->is_visible()) {
		return;
	}
	const Dictionary node = _node(selected_id);
	const double duration = shot.is_empty() ? 5.0 : double(shot["duration"]);
	curve_param_option->clear();
	if (node.is_empty()) {
		curve_component_option->hide();
		curve_view->set_curve(Array(), duration, time, -1, -1);
		key_time_spin->set_editable(false);
		key_interp_option->set_disabled(true);
		delete_key_button->set_disabled(true);
		return;
	}
	const Dictionary params = node["params"];
	const Array keys = params.keys();
	PackedStringArray animatable;
	for (int i = 0; i < keys.size(); i++) {
		if (StudioKimyaGraph::is_animatable_param(keys[i], params[keys[i]])) {
			animatable.push_back(keys[i]);
		}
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
	for (int i = 0; i < animatable.size(); i++) {
		curve_param_option->add_item(String(StudioKimyaGraph::has_keys(node, animatable[i]) ? U"\u25C6 " : U"   ") + animatable[i].capitalize());
		curve_param_option->set_item_metadata(i, animatable[i]);
		if (animatable[i] == curve_param) {
			curve_param_option->select(i);
		}
	}
	Vector<double> comps;
	_number_comps(params.get(curve_param, Variant()), comps);
	curve_component_option->clear();
	curve_component_option->set_visible(comps.size() > 1);
	if (comps.size() > 1) {
		curve_component_option->add_item(TTR("All"));
		for (int c = 0; c < comps.size(); c++) {
			curve_component_option->add_item(comps.size() == 4 ? COLOR_COMPONENT_NAMES[c] : (c < 3 ? COMPONENT_NAMES[c] : "?"));
		}
		curve_component = CLAMP(curve_component, -1, comps.size() - 1);
		curve_component_option->select(curve_component + 1);
	} else {
		curve_component = -1;
	}
	const Array curve = _curve_keys();
	if (selected_key >= curve.size()) {
		selected_key = -1;
	}
	curve_view->set_curve(curve, duration, time, selected_key, curve_component);
	const bool has_key = selected_key >= 0;
	key_time_spin->set_editable(has_key);
	key_interp_option->set_disabled(!has_key);
	delete_key_button->set_disabled(!has_key);
	if (has_key) {
		const Dictionary key = curve[selected_key];
		key_time_spin->set_max(MAX(duration, double(key["t"])));
		key_time_spin->set_value_no_signal(key["t"]);
		key_interp_option->select(MAX(0, StudioKimyaGraph::get_interpolations().find(String(key.get("interp", "smooth")))));
	}
}

void StudioKimyaNodesPage::_curve_param_selected(int p_index) {
	curve_param = curve_param_option->get_item_metadata(p_index);
	selected_key = -1;
	_refresh_curves();
}

void StudioKimyaNodesPage::_curve_component_selected(int p_index) {
	curve_component = p_index - 1;
	_refresh_curves();
}

void StudioKimyaNodesPage::_curve_key_selected(int p_index) {
	selected_key = p_index;
	const Array keys = _curve_keys();
	if (p_index >= 0 && p_index < keys.size()) {
		_seek(Dictionary(keys[p_index])["t"]);
	} else {
		_refresh_curves();
	}
}

void StudioKimyaNodesPage::_curve_seek(double p_time) {
	selected_key = -1;
	_seek(p_time);
}

// Moves the selected key to p_time (snapped to a frame) and sets one component of its value. A key can't land
// on another key's time.
void StudioKimyaNodesPage::_curve_key_moved(int p_index, double p_time, int p_component, double p_value) {
	Array keys = _curve_keys();
	if (p_index < 0 || p_index >= keys.size()) {
		return;
	}
	Dictionary key = keys[p_index];
	const double snapped = Math::round(p_time * fps) / fps;
	bool free = true;
	for (int i = 0; i < keys.size(); i++) {
		free = free && (i == p_index || Math::abs(double(Dictionary(keys[i])["t"]) - snapped) >= StudioKimyaGraph::KEY_TIME_EPSILON);
	}
	if (free) {
		key["t"] = snapped;
	}
	const Variant value = key["v"];
	if (value.get_type() == Variant::ARRAY) {
		Array array = Array(value).duplicate();
		if (p_component >= 0 && p_component < array.size()) {
			array[p_component] = p_value;
		}
		key["v"] = array;
	} else {
		key["v"] = p_value;
	}
	StudioKimyaGraph::sort_keys(keys);
	const double key_time = key["t"];
	for (int i = 0; i < keys.size(); i++) {
		if (Math::abs(double(Dictionary(keys[i])["t"]) - key_time) < StudioKimyaGraph::KEY_TIME_EPSILON) {
			selected_key = i; // Times are unique, so this is the moved key.
		}
	}
	_set_dirty();
	_apply_time();
	_refresh_key_buttons();
	_refresh_curves();
}

void StudioKimyaNodesPage::_key_time_changed(double p_value) {
	const Array keys = _curve_keys();
	if (selected_key >= 0 && selected_key < keys.size()) {
		const Dictionary key = keys[selected_key];
		Vector<double> comps;
		_number_comps(key["v"], comps);
		_curve_key_moved(selected_key, p_value, comps.size() > 1 ? 0 : -1, comps.is_empty() ? 0.0 : comps[0]);
	}
}

void StudioKimyaNodesPage::_key_interp_selected(int p_index) {
	const Array keys = _curve_keys();
	if (selected_key >= 0 && selected_key < keys.size()) {
		Dictionary key = keys[selected_key];
		const PackedStringArray interps = StudioKimyaGraph::get_interpolations();
		key["interp"] = interps[CLAMP(p_index, 0, interps.size() - 1)];
		_set_dirty();
		_apply_time();
		_refresh_curves();
	}
}

void StudioKimyaNodesPage::_delete_key() {
	Dictionary node = _node(selected_id);
	Array keys = _curve_keys();
	if (node.is_empty() || selected_key < 0 || selected_key >= keys.size()) {
		return;
	}
	keys.remove_at(selected_key);
	if (keys.is_empty()) {
		Dictionary(node["keyframes"]).erase(curve_param);
	}
	selected_key = -1;
	_set_dirty();
	_apply_time();
	_refresh_curves();
	_queue_inspector();
}

// ---------------------------------------------------------------------------------------------
// Viewer and gizmo.

Node3D *StudioKimyaNodesPage::_selected_holder() const {
	if (!live.nodes.has(selected_id)) {
		return nullptr;
	}
	const Vector<Node3D *> &holders = live.nodes[selected_id];
	return holders.is_empty() ? nullptr : holders[0];
}

StudioGizmo3D::State StudioKimyaNodesPage::gizmo_get_state() const {
	StudioGizmo3D::State state;
	const Dictionary node = _node(selected_id);
	const String type = node.get("type", String());
	Node3D *holder = _selected_holder();
	if (node.is_empty() || type == "merge" || type == "render" || StudioKimyaGraph::is_overlay_type(type) || !holder || !holder->is_inside_tree()) {
		return state;
	}
	const Dictionary params = node["params"];
	state.valid = true;
	state.position = holder->get_global_transform().origin;
	state.rotation_deg = holder->get_rotation_degrees();
	state.scalable = params.has("scale");
	if (state.scalable) {
		const Vector3 scale = holder->get_scale();
		AABB bounds = StudioPropBuilder::node_bounds(holder);
		if (bounds.size == Vector3()) {
			bounds = AABB(Vector3(-0.5, 0, -0.5), Vector3(1, 1, 1));
		}
		state.relative = true;
		state.size = scale;
		state.extent = (bounds.size * scale).maxf(0.05);
		state.center_offset = bounds.get_center() * scale;
	}
	return state;
}

// Dragged handles write the node's own parameters (keyed at the current time when Auto Key is on or the value
// is already animated), in its parent's space.
void StudioKimyaNodesPage::gizmo_set_state(const StudioGizmo3D::State &p_state) {
	Node3D *holder = _selected_holder();
	if (!holder || !holder->is_inside_tree()) {
		return;
	}
	const Node3D *parent = holder->get_parent_node_3d();
	const Vector3 local = parent ? parent->get_global_transform().affine_inverse().xform(p_state.position) : p_state.position;
	const Vector3 old_position = holder->get_position();
	const Vector3 old_rotation = holder->get_rotation_degrees();
	const Vector3 old_scale = holder->get_scale();
	if (!local.is_equal_approx(old_position)) {
		_write_value("param", "position", _vec_array(local));
	}
	if (!p_state.rotation_deg.is_equal_approx(old_rotation)) {
		_write_value("param", "rotation_deg", _vec_array(p_state.rotation_deg));
	}
	if (p_state.scalable && !p_state.size.is_equal_approx(old_scale)) {
		_write_value("param", "scale", _vec_array(p_state.size));
	}
	_queue_inspector();
}

void StudioKimyaNodesPage::_viewport_input(const Ref<InputEvent> &p_event) {
	gizmo.set_snaps(0.05, 5.0);
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid() && button->get_button_index() == MouseButton::LEFT) {
		if (button->is_pressed()) {
			viewport->grab_focus();
		}
		if (gizmo.handle_button(button)) {
			viewport->accept_event();
		}
		return;
	}
	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid() && gizmo.handle_motion(motion)) {
		viewport->accept_event();
	}
}

void StudioKimyaNodesPage::_mode_pressed(int p_mode) {
	static const StudioGizmo3D::Mode modes[] = { StudioGizmo3D::MODE_MOVE, StudioGizmo3D::MODE_ROTATE, StudioGizmo3D::MODE_SCALE };
	gizmo.set_mode(modes[p_mode]);
	for (int i = 0; i < 3; i++) {
		mode_buttons[i]->set_pressed_no_signal(i == p_mode);
	}
}

void StudioKimyaNodesPage::_notification(int p_what) {
	if (p_what == NOTIFICATION_VISIBILITY_CHANGED && is_visible_in_tree()) {
		_refresh_project();
		_refresh_shot_list();
	} else if (p_what == NOTIFICATION_PROCESS && is_visible_in_tree()) {
		if (playing && !shot.is_empty()) {
			const double duration = MAX(double(shot["duration"]), 0.01);
			play_clock += get_process_delta_time();
			if (play_clock >= duration) {
				play_clock = Math::fmod(play_clock, duration); // Loops.
			}
			// The shown time is always a whole frame; each frame is evaluated on its own.
			const double frame_time = Math::floor(play_clock * fps + 1e-6) / fps;
			if (!Math::is_equal_approx(frame_time, time)) {
				time = frame_time;
				_apply_time();
				_update_time_ui();
			}
		}
		gizmo.update(); // Keeps the handles a constant size on screen as the camera moves.
	}
}

// ---------------------------------------------------------------------------------------------

StudioKimyaNodesPage::StudioKimyaNodesPage() {
	set_v_size_flags(SIZE_EXPAND_FILL);

	// Shot toolbar.
	HBoxContainer *shot_bar = memnew(HBoxContainer);
	add_child(shot_bar);
	Label *shot_label = memnew(Label);
	shot_label->set_text(TTR("Shot:"));
	shot_bar->add_child(shot_label);
	shot_option = memnew(OptionButton);
	shot_option->set_custom_minimum_size(Size2(180, 0) * EDSCALE);
	shot_option->set_tooltip_text(TTR("The shots in res://shots."));
	shot_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioKimyaNodesPage::_shot_selected));
	shot_bar->add_child(shot_option);
	Button *new_shot = memnew(Button);
	new_shot->set_text(TTR("+ New Shot"));
	new_shot->set_tooltip_text(TTR("A new shot with a Camera and a Sun merged into a Render node."));
	new_shot->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaNodesPage::_new_shot));
	shot_bar->add_child(new_shot);
	save_button = memnew(Button);
	save_button->set_text(TTR("Save Shot"));
	save_button->set_tooltip_text(TTR("Write the shot to res://shots (Save All and Ctrl+S save it too)."));
	save_button->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaNodesPage::_save_pressed));
	shot_bar->add_child(save_button);
	Label *duration_label = memnew(Label);
	duration_label->set_text(TTR("Duration (s):"));
	shot_bar->add_child(duration_label);
	duration_spin = memnew(SpinBox);
	duration_spin->set_min(0.1);
	duration_spin->set_max(3600);
	duration_spin->set_step(0.01);
	duration_spin->set_value_no_signal(5.0);
	duration_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioKimyaNodesPage::_duration_changed));
	shot_bar->add_child(duration_spin);
	shot_bar->add_child(memnew(VSeparator));
	add_node_button = memnew(MenuButton);
	add_node_button->set_text(TTR("+ Add Node"));
	add_node_button->set_flat(false);
	graph_menu = memnew(PopupMenu);
	const PackedStringArray types = StudioKimyaGraph::get_node_types();
	for (int i = 0; i < types.size(); i++) {
		add_node_button->get_popup()->add_item(StudioKimyaGraph::get_type_label(types[i]), i);
		graph_menu->add_item(StudioKimyaGraph::get_type_label(types[i]), i);
	}
	add_node_button->get_popup()->connect("about_to_popup", callable_mp(this, &StudioKimyaNodesPage::_add_menu_about_to_popup));
	add_node_button->get_popup()->connect("id_pressed", callable_mp(this, &StudioKimyaNodesPage::_add_node));
	graph_menu->connect("id_pressed", callable_mp(this, &StudioKimyaNodesPage::_add_node));
	add_child(graph_menu);
	rig_editor = memnew(StudioKimyaRigEditor);
	rig_editor->set_saved_callback(callable_mp(this, &StudioKimyaNodesPage::_rig_saved));
	add_child(rig_editor);
	lyrics_dialog = memnew(EditorFileDialog);
	lyrics_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_FILE);
	lyrics_dialog->set_access(FileDialog::ACCESS_FILESYSTEM); // Lyrics often live outside the project.
	lyrics_dialog->add_filter("*.srt, *.lrc", TTR("Subtitles / Lyrics"));
	lyrics_dialog->set_title(TTR("Import Lyrics or Subtitles"));
	lyrics_dialog->connect("file_selected", callable_mp(this, &StudioKimyaNodesPage::_lyrics_selected));
	add_child(lyrics_dialog);
	shot_bar->add_child(add_node_button);
	const char *mode_names[] = { TTRC("Move"), TTRC("Rotate"), TTRC("Scale") };
	for (int i = 0; i < 3; i++) {
		mode_buttons[i] = memnew(Button);
		mode_buttons[i]->set_text(TTRGET(mode_names[i]));
		mode_buttons[i]->set_toggle_mode(true);
		mode_buttons[i]->set_pressed_no_signal(i == 0);
		mode_buttons[i]->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaNodesPage::_mode_pressed).bind(i));
		shot_bar->add_child(mode_buttons[i]);
	}
	auto_key_button = memnew(Button);
	auto_key_button->set_text(TTR("Auto Key"));
	auto_key_button->set_toggle_mode(true);
	auto_key_button->set_tooltip_text(TTR("On: every edit (inspector or gizmo) keys the value at the current time. Off: values that already have keys are still keyed; the rest change their static value."));
	shot_bar->add_child(auto_key_button);
	camera_view_button = memnew(Button);
	camera_view_button->set_text(TTR("Render Camera"));
	camera_view_button->set_toggle_mode(true);
	camera_view_button->set_tooltip_text(TTR("Look through the shot's render camera. Off: a free orbit / fly view."));
	camera_view_button->connect(SceneStringName(toggled), callable_mp(this, &StudioKimyaNodesPage::_camera_view_toggled));
	shot_bar->add_child(camera_view_button);

	// Playback bar.
	HBoxContainer *play_bar = memnew(HBoxContainer);
	add_child(play_bar);
	play_button = memnew(Button);
	play_button->set_text(TTR("Play"));
	play_button->set_custom_minimum_size(Size2(64, 0) * EDSCALE);
	play_button->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaNodesPage::_play_pressed));
	play_bar->add_child(play_button);
	Button *stop_button = memnew(Button);
	stop_button->set_text(TTR("Stop"));
	stop_button->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaNodesPage::_stop_pressed));
	play_bar->add_child(stop_button);
	scrubber = memnew(HSlider);
	scrubber->set_h_size_flags(SIZE_EXPAND_FILL);
	scrubber->set_v_size_flags(SIZE_SHRINK_CENTER);
	scrubber->connect(SceneStringName(value_changed), callable_mp(this, &StudioKimyaNodesPage::_scrubber_changed));
	play_bar->add_child(scrubber);
	time_label = memnew(Label);
	time_label->set_custom_minimum_size(Size2(300, 0) * EDSCALE);
	play_bar->add_child(time_label);
	curves_button = memnew(Button);
	curves_button->set_text(TTR("Curves"));
	curves_button->set_toggle_mode(true);
	curves_button->set_tooltip_text(TTR("Show the keyframe and curve editor for the selected node."));
	curves_button->connect(SceneStringName(toggled), callable_mp(this, &StudioKimyaNodesPage::_curves_toggled));
	play_bar->add_child(curves_button);

	status_label = memnew(Label);
	status_label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	status_label->set_mouse_filter(MOUSE_FILTER_PASS);
	status_label->add_theme_color_override(SceneStringName(font_color), Color(1.0, 0.8, 0.45));
	add_child(status_label);

	// Workspace: graph (with the curve drawer under it), inspector, viewer.
	HSplitContainer *columns = StudioUI::make_columns();
	add_child(columns);

	VSplitContainer *left = memnew(VSplitContainer);
	left->set_h_size_flags(SIZE_EXPAND_FILL);
	left->set_stretch_ratio(1.3);
	graph = memnew(GraphEdit);
	graph->set_v_size_flags(SIZE_EXPAND_FILL);
	graph->set_right_disconnects(true);
	graph->connect("connection_request", callable_mp(this, &StudioKimyaNodesPage::_connection_request), CONNECT_DEFERRED);
	graph->connect("disconnection_request", callable_mp(this, &StudioKimyaNodesPage::_disconnection_request), CONNECT_DEFERRED);
	graph->connect("node_selected", callable_mp(this, &StudioKimyaNodesPage::_node_selected));
	graph->connect("delete_nodes_request", callable_mp(this, &StudioKimyaNodesPage::_delete_nodes_request), CONNECT_DEFERRED);
	graph->connect("popup_request", callable_mp(this, &StudioKimyaNodesPage::_graph_popup_request));
	left->add_child(graph);

	curve_drawer = memnew(VBoxContainer);
	curve_drawer->set_custom_minimum_size(Size2(0, 200) * EDSCALE);
	curve_drawer->hide();
	HBoxContainer *curve_bar = memnew(HBoxContainer);
	curve_drawer->add_child(curve_bar);
	curve_param_option = memnew(OptionButton);
	curve_param_option->set_custom_minimum_size(Size2(140, 0) * EDSCALE);
	curve_param_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioKimyaNodesPage::_curve_param_selected));
	curve_bar->add_child(curve_param_option);
	curve_component_option = memnew(OptionButton);
	curve_component_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioKimyaNodesPage::_curve_component_selected));
	curve_bar->add_child(curve_component_option);
	curve_bar->add_child(memnew(VSeparator));
	Label *key_label = memnew(Label);
	key_label->set_text(TTR("Key at (s):"));
	curve_bar->add_child(key_label);
	key_time_spin = memnew(SpinBox);
	key_time_spin->set_step(0.001);
	key_time_spin->set_max(3600);
	key_time_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioKimyaNodesPage::_key_time_changed));
	curve_bar->add_child(key_time_spin);
	key_interp_option = memnew(OptionButton);
	const PackedStringArray interps = StudioKimyaGraph::get_interpolations();
	for (int i = 0; i < interps.size(); i++) {
		key_interp_option->add_item(interps[i].capitalize());
	}
	key_interp_option->set_tooltip_text(TTR("How the curve leaves this key: Linear, Smooth (cubic) or Stepped (held until the next key)."));
	key_interp_option->connect(SceneStringName(item_selected), callable_mp(this, &StudioKimyaNodesPage::_key_interp_selected));
	curve_bar->add_child(key_interp_option);
	delete_key_button = memnew(Button);
	delete_key_button->set_text(TTR("Delete Key"));
	StudioUI::style_delete_button(delete_key_button);
	delete_key_button->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaNodesPage::_delete_key));
	curve_bar->add_child(delete_key_button);
	curve_view = memnew(StudioKimyaCurveView);
	curve_view->set_callbacks(callable_mp(this, &StudioKimyaNodesPage::_curve_key_selected), callable_mp(this, &StudioKimyaNodesPage::_curve_seek), callable_mp(this, &StudioKimyaNodesPage::_curve_key_moved));
	curve_drawer->add_child(curve_view);
	left->add_child(curve_drawer);
	columns->add_child(StudioUI::frame(left));

	ScrollContainer *inspector_scroll = memnew(ScrollContainer);
	inspector_scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	inspector_scroll->set_custom_minimum_size(Size2(300, 0) * EDSCALE);
	inspector_scroll->set_stretch_ratio(0.7);
	inspector_scroll->set_h_size_flags(SIZE_EXPAND_FILL);
	inspector = memnew(VBoxContainer);
	inspector->set_h_size_flags(SIZE_EXPAND_FILL);
	inspector_scroll->add_child(inspector);
	columns->add_child(StudioUI::frame(inspector_scroll));

	viewer_frame = memnew(AspectRatioContainer);
	viewer_frame->set_ratio(16.0 / 9.0);
	viewer_frame->set_h_size_flags(SIZE_EXPAND_FILL);
	viewer_frame->set_stretch_ratio(1.6);
	viewport = memnew(StudioPropViewport);
	viewport->set_h_size_flags(SIZE_EXPAND_FILL);
	viewport->set_v_size_flags(SIZE_EXPAND_FILL);
	viewport->set_tooltip_text(TTR("Drag the gizmo handles to move, rotate or scale the selected node. Middle-drag orbits, the wheel zooms; hold the right button to fly (W A S D, Q / E)."));
	viewport->connect(SceneStringName(gui_input), callable_mp(this, &StudioKimyaNodesPage::_viewport_input));
	viewer_frame->add_child(viewport);
	columns->add_child(StudioUI::frame(viewer_frame));
	gizmo.setup(viewport, this);

	_update_time_ui();
	_queue_inspector();
	set_process(true);

#ifdef DEBUG_ENABLED
	const String failures = StudioKimyaGraph::self_test();
	if (!failures.is_empty()) {
		ERR_PRINT("Kimya graph self-test failed: " + failures);
	}
#endif
}
