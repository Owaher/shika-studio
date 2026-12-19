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
#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/input/input.h"
#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "core/templates/hash_set.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/editor_string_names.h"
#include "editor/plugins/studio_drag_number.h"
#include "editor/plugins/studio_theme.h"
#include "editor/plugins/studio_editor_plugin.h" // StudioUI.
#include "editor/gui/editor_file_dialog.h"
#include "editor/plugins/studio_balloons.h"
#include "editor/plugins/studio_database_page.h"
#include "editor/plugins/studio_dialogue_boxes.h"
#include "editor/plugins/studio_kimya_dock.h"
#include "editor/plugins/studio_kimya_keyframes.h"
#include "editor/plugins/studio_kimya_project.h"
#include "editor/plugins/studio_kimya_puppet.h"
#include "editor/plugins/studio_kimya_text.h"
#include "editor/plugins/studio_kimya_timeline.h"
#include "editor/plugins/studio_kimya_video.h"
#include "editor/plugins/studio_lighting_presets.h"
#include "editor/plugins/studio_prop_builder.h"
#include "editor/plugins/studio_prop_viewport.h"
#include "editor/plugins/studio_scene3d_builder.h"
#include "editor/plugins/studio_tiles_3d.h"
#include "editor/plugins/studio_ui_fx.h"
#include "editor/themes/editor_scale.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/light_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/node_3d.h"
#include "scene/3d/visual_instance_3d.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/color_picker.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/graph_edit.h"
#include "scene/gui/graph_node.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/option_button.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/progress_bar.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/separator.h"
#include "scene/main/viewport.h"
#include "scene/resources/style_box_flat.h"
#include "scene/gui/split_container.h"
#include "scene/gui/text_edit.h"
#include "scene/main/viewport.h"
#include "scene/resources/immediate_mesh.h"
#include "scene/resources/material.h"
#include "scene/resources/style_box_flat.h"

static constexpr const char *INT_KEYS[] = { "animate_on_n", "frame", "tile_column", "tile_row" };
static constexpr const char *COMPONENT_NAMES[] = { "X", "Y", "Z" };
static constexpr const char *COLOR_COMPONENT_NAMES[] = { "R", "G", "B", "A" };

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

static Ref<StyleBoxFlat> _title_style(const Color &p_color, bool p_selected) {
	Ref<StyleBoxFlat> style;
	style.instantiate();
	style->set_bg_color(p_color.darkened(p_selected ? 0.35 : 0.55));
	style->set_content_margin_all(5 * EDSCALE);
	if (p_selected) {
		style->set_border_width_all(int(Math::round(2 * EDSCALE)));
		style->set_border_color(Color(1, 1, 1));
	}
	return style;
}

// ---------------------------------------------------------------------------------------------
// Frame guide and picking.

Rect2 StudioKimyaFrameGuide::fit(const Size2 &p_size, double p_aspect) {
	Size2 size = p_size;
	if (size.x > size.y * p_aspect) {
		size.x = size.y * p_aspect;
	} else {
		size.y = size.x / p_aspect;
	}
	return Rect2((p_size - size) * 0.5, size);
}

void StudioKimyaFrameGuide::set_frame(double p_aspect, bool p_masked) {
	aspect = p_aspect;
	masked = p_masked;
	queue_redraw();
}

void StudioKimyaFrameGuide::_notification(int p_what) {
	if (p_what != NOTIFICATION_DRAW) {
		return;
	}
	const Size2 size = get_size();
	const Rect2 frame = fit(size, aspect);
	if (masked) {
		const Color shade(0, 0, 0, 0.65);
		const Point2 end = frame.position + frame.size;
		draw_rect(Rect2(0, 0, size.x, frame.position.y), shade);
		draw_rect(Rect2(0, end.y, size.x, size.y - end.y), shade);
		draw_rect(Rect2(0, frame.position.y, frame.position.x, frame.size.y), shade);
		draw_rect(Rect2(end.x, frame.position.y, size.x - end.x, frame.size.y), shade);
	}
	draw_rect(frame, Color(1, 1, 1, masked ? 0.6 : 0.25), false, EDSCALE);
}

void StudioKimyaMarquee::set_box(const Rect2 &p_box) {
	box = p_box;
	queue_redraw();
}

void StudioKimyaMarquee::clear() {
	box = Rect2();
	queue_redraw();
}

void StudioKimyaMarquee::_notification(int p_what) {
	if (p_what == NOTIFICATION_DRAW && box.has_area()) {
		draw_rect(box, Color(0.4, 0.65, 1.0, 0.15));
		draw_rect(box, Color(0.55, 0.78, 1.0, 0.9), false, EDSCALE);
	}
}

// Grows r_box, in the space p_to_local leads to, by every visible mesh, sprite and label under p_node.
// Nodes in p_skip (other graph nodes' holders) belong to someone else.
static void _merge_bounds(Node *p_node, const Transform3D &p_to_local, const HashSet<const Node *> &p_skip, AABB &r_box, bool &r_any) {
	for (int i = 0; i < p_node->get_child_count(); i++) {
		Node *child = p_node->get_child(i);
		if (p_skip.has(child) || child->has_meta(SNAME("ray_range"))) {
			continue; // A god ray is light, not the object's size.
		}
		const GeometryInstance3D *geometry = Object::cast_to<GeometryInstance3D>(child);
		if (geometry && geometry->is_visible_in_tree()) {
			const AABB box = (p_to_local * geometry->get_global_transform()).xform(geometry->get_aabb());
			r_box = r_any ? r_box.merge(box) : box;
			r_any = true;
		}
		_merge_bounds(child, p_to_local, p_skip, r_box, r_any);
	}
}

// p_box is in p_transform's space; r_distance is along the world ray.
static bool _ray_box(const Vector3 &p_origin, const Vector3 &p_direction, const Transform3D &p_transform, const AABB &p_box, real_t &r_distance) {
	if (p_transform.basis.determinant() == 0) {
		return false;
	}
	const Transform3D inverse = p_transform.affine_inverse();
	const Vector3 origin = inverse.xform(p_origin);
	const Vector3 direction = inverse.basis.xform(p_direction);
	const AABB box = p_box.grow(0.02); // So a flat quad can be hit edge-on.
	const Vector3 low = box.position;
	const Vector3 high = box.position + box.size;
	real_t entry = 0;
	real_t exit = 1e20;
	for (int axis = 0; axis < 3; axis++) {
		if (Math::abs(direction[axis]) < 1e-9) {
			if (origin[axis] < low[axis] || origin[axis] > high[axis]) {
				return false;
			}
			continue;
		}
		const real_t a = (low[axis] - origin[axis]) / direction[axis];
		const real_t b = (high[axis] - origin[axis]) / direction[axis];
		entry = MAX(entry, MIN(a, b));
		exit = MIN(exit, MAX(a, b));
	}
	r_distance = entry;
	return entry <= exit;
}

// A framed, titled box for the side column.
// ---------------------------------------------------------------------------------------------
// Shots.

void StudioKimyaNodesPage::_refresh_project() {
	String error;
	const Dictionary output = StudioKimyaProject::read_output(error);
	fps = MAX(1.0, double(output.get("fps", 12)));
	frame_aspect = MAX(double(output.get("width", 1920)), 1.0) / MAX(double(output.get("height", 1080)), 1.0);
	time = Math::floor(time * fps + 1e-6) / fps;
	overlays_dirty = true;
	_apply_time();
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
	playing = false;
	time = 0.0;
	play_clock = 0.0;
	opened_clip = String();
	mixer->stop();
	duration_spin->set_value_no_signal(shot["duration"]);
	_reset_history();
	_graph_changed();
	viewport->frame_prop();
	graph_frame_delay = 2; // Once the new nodes have their sizes.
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
	const String prefix = _shot_prefix();
	const int n = _free_shot_number(prefix);
	const String id = prefix + itos(n).pad_zeros(2);
	shot = StudioKimyaGraph::default_shot(id, vformat("Shot %s", itos(n).pad_zeros(2)));
	shot_path = StudioKimyaGraph::path_for_id(id);
	selected_id = String();
	time = 0.0;
	play_clock = 0.0;
	playing = false;
	opened_clip = String();
	mixer->stop();
	duration_spin->set_value_no_signal(shot["duration"]);
	_set_dirty();
	_reset_history(); // A new shot starts with nothing to undo.
	_graph_changed();
	graph_frame_delay = 2;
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

void StudioKimyaNodesPage::_set_dirty() {
	const bool was_dirty = dirty;
	dirty = true;
	history_pending = true;
	overlays_dirty = true;
	_refresh_keys();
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

// + Add Node > Lights: menu IDs above every node type index.
static constexpr int LIGHT_MENU_BASE = 1000;
static constexpr int LIGHT_KINDS = 3;
static const char *LIGHT_TYPES[LIGHT_KINDS] = { "directional", "omni", "spot" };
static const char *LIGHT_LABELS[LIGHT_KINDS] = { TTRC("Directional Light"), TTRC("Omni Light"), TTRC("Spot Light") };

void StudioKimyaNodesPage::_add_node(int p_type_index) {
	const PackedStringArray types = StudioKimyaGraph::get_node_types();
	const int light_kind = p_type_index - LIGHT_MENU_BASE;
	if (light_kind >= 0 && light_kind < LIGHT_KINDS) {
		p_type_index = types.find("light");
	}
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
	if (light_kind >= 0 && light_kind < LIGHT_KINDS) {
		node["name"] = String(TTRGET(LIGHT_LABELS[light_kind]));
		Dictionary params = node["params"];
		params["light_type"] = LIGHT_TYPES[light_kind];
		// Somewhere it lights the origin from: a sun aimed down, an omni and a spot overhead.
		if (light_kind == 0) {
			params["rotation_deg"] = _vec_array(Vector3(-45, -30, 0));
		} else {
			params["position"] = _vec_array(Vector3(0, light_kind == 1 ? 2.0 : 3.0, 0));
			if (light_kind == 2) {
				params["rotation_deg"] = _vec_array(Vector3(-90, 0, 0));
			}
		}
	}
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
	_set_dirty();
	_graph_changed();
}

// The toolbar's + Add Node places the new node in the middle of the visible graph.
void StudioKimyaNodesPage::_add_menu_about_to_popup() {
	add_position = (graph->get_scroll_offset() + graph->get_size() * 0.5) / graph->get_zoom() / EDSCALE;
}

void StudioKimyaNodesPage::_graph_popup_request(const Vector2 &p_position) {
	add_position = (p_position + graph->get_scroll_offset()) / graph->get_zoom() / EDSCALE;
	_show_graph_menu(graph->get_screen_position() + p_position);
}

// Menu IDs. "Add Node" is a submenu whose IDs are node type indices.
enum {
	GRAPH_MENU_DUPLICATE = 1,
	GRAPH_MENU_CUT,
	GRAPH_MENU_COPY,
	GRAPH_MENU_PASTE,
	GRAPH_MENU_DISCONNECT,
	GRAPH_MENU_DELETE,
	GRAPH_MENU_FRAME_VIDEO,
	GRAPH_MENU_FRAME_IMAGE,
	GRAPH_MENU_RENAME,
};

void StudioKimyaNodesPage::_show_graph_menu(const Vector2 &p_screen_position) {
	const bool none = _selected_ids().is_empty();
	graph_menu->set_item_disabled(graph_menu->get_item_index(GRAPH_MENU_RENAME), _node(selected_id).is_empty());
	const int selection_items[] = { GRAPH_MENU_DUPLICATE, GRAPH_MENU_CUT, GRAPH_MENU_COPY, GRAPH_MENU_DISCONNECT, GRAPH_MENU_DELETE };
	for (const int id : selection_items) {
		graph_menu->set_item_disabled(graph_menu->get_item_index(id), none);
	}
	graph_menu->set_item_disabled(graph_menu->get_item_index(GRAPH_MENU_PASTE), clipboard_nodes.is_empty() || shot.is_empty());
	const String selected_type = _node(selected_id).get("type", String());
	graph_menu->set_item_disabled(graph_menu->get_item_index(GRAPH_MENU_FRAME_VIDEO), selected_type != "video_plane");
	graph_menu->set_item_disabled(graph_menu->get_item_index(GRAPH_MENU_FRAME_IMAGE), selected_type != "image_plane");
	graph_menu->set_position(p_screen_position);
	graph_menu->reset_size();
	graph_menu->popup();
}

void StudioKimyaNodesPage::_graph_menu_pressed(int p_id) {
	switch (p_id) {
		case GRAPH_MENU_DUPLICATE: {
			_duplicate_selection();
		} break;
		case GRAPH_MENU_RENAME: {
			_ask_rename(selected_id);
		} break;
		case GRAPH_MENU_FRAME_VIDEO:
		case GRAPH_MENU_FRAME_IMAGE: {
			_frame_camera_on_plane();
		} break;
		case GRAPH_MENU_CUT: {
			_cut_selection();
		} break;
		case GRAPH_MENU_COPY: {
			_copy_selection();
		} break;
		case GRAPH_MENU_PASTE: {
			_paste_clipboard();
		} break;
		case GRAPH_MENU_DISCONNECT: {
			_disconnect_selection();
		} break;
		case GRAPH_MENU_DELETE: {
			_delete_nodes(_selected_ids());
		} break;
	}
}

void StudioKimyaNodesPage::_toggle_hidden(const String &p_id) {
	Dictionary node = _node(p_id);
	if (node.is_empty()) {
		return;
	}
	if (String(node["type"]) == "render") {
		status_label->set_text(TTR("The Render node can't be hidden."));
		return;
	}
	_commit_history(); // Its own undo step.
	const bool hide = !StudioKimyaGraph::is_hidden(node);
	node["hidden"] = hide;
	_set_dirty();
	_graph_changed();
	_commit_history();
	status_label->set_text(vformat(hide ? TTR("%s is hidden (double-click it again to show it).") : TTR("%s is shown."), String(node.get("name", p_id))));
}

void StudioKimyaNodesPage::_ask_rename(const String &p_id) {
	const Dictionary node = _node(p_id);
	if (node.is_empty()) {
		return;
	}
	rename_id = p_id;
	rename_edit->set_text(node.get("name", p_id));
	rename_dialog->popup_centered(Size2(380, 90) * EDSCALE);
	rename_edit->grab_focus();
	rename_edit->select_all();
}

void StudioKimyaNodesPage::_rename_confirmed() {
	_commit_history();
	if (StudioKimyaGraph::rename_node(shot, rename_id, rename_edit->get_text())) {
		_set_dirty();
		_rebuild_graph(); // The card headers and the outliner.
		_queue_inspector(); // The Name field.
		_commit_history();
	}
}

void StudioKimyaNodesPage::_graph_node_input(const Ref<InputEvent> &p_event, const String &p_id) {
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_null() || !button->is_pressed()) {
		return;
	}
	if (button->get_button_index() == MouseButton::LEFT) {
		if (button->is_double_click()) {
			// The title bar renames; the rest of the card hides or shows the node. Deferred: both rebuild the cards.
			GraphNode *card = Object::cast_to<GraphNode>(graph->get_node_or_null(NodePath(p_id)));
			if (card) {
				const Control *title = card->get_titlebar_hbox();
				card->accept_event();
				if (title && title->get_rect().has_point(button->get_position())) {
					callable_mp(this, &StudioKimyaNodesPage::_ask_rename).call_deferred(p_id);
				} else {
					callable_mp(this, &StudioKimyaNodesPage::_toggle_hidden).call_deferred(p_id);
				}
			}
			return;
		}
		graph->grab_focus(); // So Delete and the clipboard keys don't stay with a field elsewhere.
		return;
	}
	if (button->get_button_index() != MouseButton::RIGHT) {
		return;
	}
	graph->grab_focus();
	GraphNode *clicked = Object::cast_to<GraphNode>(graph->get_node_or_null(NodePath(p_id)));
	if (!clicked) {
		return;
	}
	if (!clicked->is_selected()) {
		_select_only(p_id);
	}
	add_position = (graph->get_local_mouse_position() + graph->get_scroll_offset()) / graph->get_zoom() / EDSCALE;
	clicked->accept_event();
	_show_graph_menu(get_screen_position() + get_local_mouse_position());
}

// ---------------------------------------------------------------------------------------------
// Selection and clipboard.

Vector<String> StudioKimyaNodesPage::_selected_ids() const {
	Vector<String> ids;
	for (int i = 0; i < graph->get_child_count(); i++) {
		GraphNode *graph_node = Object::cast_to<GraphNode>(graph->get_child(i));
		if (graph_node && graph_node->is_selected() && !_node(graph_node->get_name()).is_empty()) {
			ids.push_back(graph_node->get_name());
		}
	}
	return ids;
}

void StudioKimyaNodesPage::_select_only(const String &p_id) {
	syncing_selection = true;
	for (int i = 0; i < graph->get_child_count(); i++) {
		if (GraphNode *graph_node = Object::cast_to<GraphNode>(graph->get_child(i))) {
			graph_node->set_selected(String(graph_node->get_name()) == p_id);
		}
	}
	syncing_selection = false;
	overlays_dirty = true;
	_select(p_id);
	_sync_outliner();
}

void StudioKimyaNodesPage::_node_deselected(Object *p_node) {
	overlays_dirty = true;
	if (!syncing_selection) {
		_sync_outliner();
	}
}

// Deep copies of the nodes and of the wires between two of them.
void StudioKimyaNodesPage::_collect_nodes(const Vector<String> &p_ids, Array &r_nodes, Array &r_links) const {
	r_nodes = Array();
	r_links = Array();
	const Array nodes = shot.get("nodes", Array());
	for (int i = 0; i < nodes.size(); i++) {
		const Dictionary node = nodes[i];
		if (p_ids.has(node["id"])) {
			r_nodes.push_back(node.duplicate(true));
		}
	}
	const Array links = shot.get("connections", Array());
	for (int i = 0; i < links.size(); i++) {
		const Dictionary link = links[i];
		if (p_ids.has(link["from"]) && p_ids.has(link["to"])) {
			r_links.push_back(link.duplicate(true));
		}
	}
}

void StudioKimyaNodesPage::_paste_nodes(const Array &p_nodes, const Array &p_links) {
	if (shot.is_empty() || p_nodes.is_empty()) {
		return;
	}
	// A shot has one Render node: it (and its wires) is left out while the shot still has it.
	bool has_render = false;
	const Array existing = shot["nodes"];
	for (int i = 0; i < existing.size(); i++) {
		has_render = has_render || String(Dictionary(existing[i])["type"]) == "render";
	}
	Array copies;
	for (int i = 0; i < p_nodes.size(); i++) {
		if (!has_render || String(Dictionary(p_nodes[i])["type"]) != "render") {
			copies.push_back(p_nodes[i]);
		}
	}
	if (copies.is_empty()) {
		status_label->set_text(TTR("The shot already has its Render node; nothing else was selected."));
		return;
	}
	_commit_history();
	HashMap<String, String> renamed; // Old ID -> new ID.
	Vector<String> created;
	Array nodes = shot["nodes"];
	for (int i = 0; i < copies.size(); i++) {
		Dictionary node = Dictionary(copies[i]).duplicate(true);
		const String id = StudioKimyaGraph::make_node_id(shot, node["type"]);
		renamed[node["id"]] = id;
		node["id"] = id;
		const Array position = node["position"];
		node["position"] = _pair(double(position[0]) + 40, double(position[1]) + 40);
		nodes.push_back(node);
		created.push_back(id);
	}
	// Balloon targets that were copied too now point at the copies.
	for (const String &id : created) {
		const Dictionary node = _node(id);
		Dictionary params = node["params"];
		const String target = params.get("target", String());
		if (renamed.has(target)) {
			params["target"] = renamed[target];
		}
	}
	for (int i = 0; i < p_links.size(); i++) {
		const Dictionary link = p_links[i];
		const String from = link["from"];
		const String to = link["to"];
		if (renamed.has(from) && renamed.has(to)) {
			StudioKimyaGraph::connect_nodes(shot, renamed[from], renamed[to], link["to_port"]);
		}
	}
	pending_selection = created;
	selected_id = created[created.size() - 1];
	_set_dirty();
	_graph_changed();
	_commit_history();
}

void StudioKimyaNodesPage::_copy_selection() {
	const Vector<String> ids = _selected_ids();
	if (ids.is_empty()) {
		return;
	}
	_collect_nodes(ids, clipboard_nodes, clipboard_links);
	status_label->set_text(vformat(TTR("Copied %d node(s)."), ids.size()));
}

void StudioKimyaNodesPage::_cut_selection() {
	const Vector<String> ids = _selected_ids();
	if (ids.is_empty()) {
		return;
	}
	_collect_nodes(ids, clipboard_nodes, clipboard_links);
	_delete_nodes(ids);
}

void StudioKimyaNodesPage::_paste_clipboard() {
	if (shot.is_empty() || clipboard_nodes.is_empty()) {
		return;
	}
	_paste_nodes(clipboard_nodes, clipboard_links);
	// The next paste lands another step down and right instead of on top of this one.
	for (int i = 0; i < clipboard_nodes.size(); i++) {
		Dictionary node = clipboard_nodes[i];
		const Array position = node["position"];
		node["position"] = _pair(double(position[0]) + 40, double(position[1]) + 40);
	}
}

void StudioKimyaNodesPage::_duplicate_selection() {
	// Its own buffer, so duplicating leaves the clipboard alone.
	Array nodes;
	Array links;
	_collect_nodes(_selected_ids(), nodes, links);
	_paste_nodes(nodes, links);
}

void StudioKimyaNodesPage::_disconnect_selection() {
	const Vector<String> ids = _selected_ids();
	const Array links = shot.get("connections", Array());
	Array kept;
	for (int i = 0; i < links.size(); i++) {
		const Dictionary link = links[i];
		if (!ids.has(link["from"]) && !ids.has(link["to"])) {
			kept.push_back(link);
		}
	}
	if (kept.size() == links.size()) {
		return;
	}
	_commit_history();
	shot["connections"] = kept;
	_set_dirty();
	_graph_changed();
	_commit_history();
}

void StudioKimyaNodesPage::_delete_nodes(const Vector<String> &p_ids) {
	if (shot.is_empty() || p_ids.is_empty()) {
		return;
	}
	_commit_history(); // Anything still pending is its own step.
	for (const String &id : p_ids) {
		StudioKimyaGraph::remove_node(shot, id);
		if (id == selected_id) {
			selected_id = String();
		}
	}
	_set_dirty();
	_graph_changed();
	_commit_history();
}

// ---------------------------------------------------------------------------------------------
// Undo.

void StudioKimyaNodesPage::_reset_history() {
	undo_stack.clear();
	redo_stack.clear();
	history_state = shot.duplicate(true);
	history_pending = false;
}

void StudioKimyaNodesPage::_commit_history() {
	if (!history_pending) {
		return;
	}
	history_pending = false;
	if (shot == history_state) {
		return;
	}
	undo_stack.push_back(history_state);
	if (undo_stack.size() > 100) {
		undo_stack.remove_at(0);
	}
	history_state = shot.duplicate(true);
	redo_stack.clear();
}

void StudioKimyaNodesPage::_restore_history() {
	shot = history_state.duplicate(true);
	if (_node(selected_id).is_empty()) {
		selected_id = String();
	}
	duration_spin->set_value_no_signal(shot["duration"]);
	_set_dirty();
	history_pending = false; // This is the step itself, not a new edit.
	time = Math::floor(MIN(time, double(shot["duration"])) * fps + 1e-6) / fps;
	play_clock = time;
	_graph_changed();
	_update_time_ui();
}

void StudioKimyaNodesPage::_undo() {
	_commit_history();
	if (undo_stack.is_empty()) {
		return;
	}
	redo_stack.push_back(history_state);
	history_state = undo_stack[undo_stack.size() - 1];
	undo_stack.remove_at(undo_stack.size() - 1);
	_restore_history();
}

void StudioKimyaNodesPage::_redo() {
	_commit_history();
	if (redo_stack.is_empty()) {
		return;
	}
	undo_stack.push_back(history_state);
	history_state = redo_stack[redo_stack.size() - 1];
	redo_stack.remove_at(redo_stack.size() - 1);
	_restore_history();
}

// ---------------------------------------------------------------------------------------------
// Keys.

void StudioKimyaNodesPage::input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_null() || !is_visible_in_tree()) {
		return;
	}
	if (!key->is_pressed()) {
		// Space over the Keyframes panel plays when it comes up, unless it was used to pan.
		if (key->get_keycode() == Key::SPACE && keyframes->take_space_tap()) {
			_play_pressed();
		}
		return;
	}
	Control *focus = get_viewport()->gui_get_focus_owner();
	// Typing in a text or numeric field (a StudioDragNumber's focus is its LineEdit) keeps every key.
	if (Object::cast_to<LineEdit>(focus) || Object::cast_to<TextEdit>(focus) || Object::cast_to<StudioDragNumber>(focus)) {
		return;
	}
	const Key code = key->get_keycode();
	const bool command = key->is_command_or_control_pressed();
	const bool shift = key->is_shift_pressed();
	if (code == Key::SPACE && !command && !shift && !key->is_alt_pressed() && !key->is_meta_pressed()) {
		if (!StudioUI::space_plays(this)) {
			return;
		}
		accept_event();
		get_viewport()->set_input_as_handled(); // So a focused button isn't clicked too.
		if (!key->is_echo() && !viewport->is_flying()) {
			if (keyframes->is_pointed_at()) {
				keyframes->arm_space();
			} else {
				_play_pressed();
			}
		}
		return;
	}
	if (code == Key::TAB && !command && !shift && !key->is_alt_pressed() && !key->is_meta_pressed()) {
		if (!key->is_echo()) {
			camera_view_button->set_pressed(!camera_view_button->is_pressed());
		}
		get_viewport()->set_input_as_handled(); // Echoes too, so holding Tab never walks the focus.
		return;
	}

	if (code == Key::F && !command && !shift && !key->is_alt_pressed() && !key->is_meta_pressed()) {
		// Not while flying, typing or in a dialog.
		if (!viewport->is_flying() && StudioUI::space_plays(this)) {
			get_viewport()->set_input_as_handled();
			if (!key->is_echo()) {
				_toggle_fullscreen();
			}
		}
		return;
	}
	if ((code == Key::LEFT || code == Key::RIGHT) && !command && !shift && !key->is_alt_pressed() && !key->is_meta_pressed()) {
		// One frame back or forward. Not while typing (LineEdit, TextEdit, StudioDragNumber, CodeEdit, a rename box), in a list or
		// slider, flying the camera, or with a dialog open.
		if (!viewport->is_flying() && StudioUI::arrow_steps(this)) {
			accept_event();
			get_viewport()->set_input_as_handled();
			_step_frame(code == Key::LEFT ? -1 : 1);
		}
		return;
	}
	if (fullscreen) {
		if (code == Key::ESCAPE) {
			get_viewport()->set_input_as_handled();
			_set_fullscreen(false);
			return;
		}
		if (code != Key::G) {
			return; // Nothing is edited while only the picture shows.
		}
	}

	// The editing keys belong to other docks while one of them has the focus.
	if ((focus && focus != this && !is_ancestor_of(focus)) || key->is_alt_pressed()) {
		return;
	}
	// Tool keys. While the right button flies the camera they are fly keys.
	if (!command && !shift && !key->is_meta_pressed() && !viewport->is_flying()) {
		const int mode = (code == Key::V || code == Key::ESCAPE) ? 0 : (code == Key::M ? 1 : (code == Key::R ? 2 : (code == Key::E ? 3 : -1)));
		if (mode >= 0 || code == Key::G) {
			get_viewport()->set_input_as_handled();
			if (key->is_echo()) {
				return;
			}
			if (mode >= 0) {
				_mode_pressed(mode);
			} else {
				_frame_selected();
			}
			return;
		}
	}
	if (code == Key::HOME && !command && !shift && (keyframes->has_key_focus() || keyframes->is_pointed_at())) {
		get_viewport()->set_input_as_handled();
		keyframes->fit_all();
		return;
	}
	const bool remove = !command && (code == Key::KEY_DELETE || code == Key::BACKSPACE);
	const bool clipboard = command && !shift && (code == Key::D || code == Key::C || code == Key::X || code == Key::V);
	const bool undo = command && !shift && code == Key::Z;
	const bool redo = command && ((shift && code == Key::Z) || (!shift && code == Key::Y));
	if (!remove && !clipboard && !undo && !redo) {
		return;
	}
	get_viewport()->set_input_as_handled();
	if (key->is_echo()) {
		return;
	}
	// With the Keyframes panel focused these act on keys, never on nodes.
	const bool on_keys = keyframes->has_key_focus();
	if (remove) {
		if (on_keys) {
			keyframes->delete_selected();
		} else {
			_delete_nodes(_selected_ids());
		}
	} else if (undo) {
		_undo();
	} else if (redo) {
		_redo();
	} else if (code == Key::D) {
		on_keys ? keyframes->duplicate_selected() : _duplicate_selection();
	} else if (code == Key::C) {
		on_keys ? keyframes->copy_selected() : _copy_selection();
	} else if (code == Key::X) {
		on_keys ? keyframes->cut_selected() : _cut_selection();
	} else {
		on_keys ? keyframes->paste_at_playhead() : _paste_clipboard();
	}
}

// ---------------------------------------------------------------------------------------------
// Stage outliner.

void StudioKimyaNodesPage::_rebuild_outliner() {
	static const char *group_names[] = { TTRC("Camera"), TTRC("Lights"), TTRC("Assets / Props"), TTRC("Characters"), TTRC("Puppets"), TTRC("Text3D"), TTRC("Overlays"), TTRC("Video / Images") };
	outliner->clear();
	const Array nodes = shot.get("nodes", Array());
	for (int g = 0; g < 8; g++) {
		bool headed = false;
		for (int i = 0; i < nodes.size(); i++) {
			const Dictionary node = nodes[i];
			const String type = node["type"];
			const bool member = (g == 0 && type == "camera") || (g == 1 && type == "light") || (g == 2 && type == "asset") || (g == 3 && type == "character") || (g == 4 && type == "puppet") || (g == 5 && type == "text3d") || (g == 6 && StudioKimyaGraph::is_overlay_type(type)) || (g == 7 && (type == "video_plane" || type == "image_plane"));
			if (!member) {
				continue;
			}
			if (!headed) {
				const int heading = outliner->add_item(TTRGET(group_names[g]));
				outliner->set_item_selectable(heading, false);
				outliner->set_item_custom_fg_color(heading, Color(0.75, 0.85, 1.0));
				headed = true;
			}
			const bool hidden = StudioKimyaGraph::is_hidden(node);
			const int index = outliner->add_item("    " + String(node.get("name", node["id"])) + "  (" + String(node["id"]) + ")" + (hidden ? String("  ") + TTR("[hidden]") : String()));
			outliner->set_item_metadata(index, node["id"]);
			Color item_color = studio_kimya_type_color(type).lightened(0.35);
			if (hidden) {
				item_color.a = 0.4;
			}
			outliner->set_item_custom_fg_color(index, item_color);
		}
	}
	_sync_outliner();
}

// A heading's metadata is null, which reads as an empty ID.
static String _item_id(const ItemList *p_list, int p_index) {
	const Variant metadata = p_list->get_item_metadata(p_index);
	return metadata.get_type() == Variant::STRING ? String(metadata) : String();
}

// The graph's selection is the real one; the outliner mirrors it.
void StudioKimyaNodesPage::_sync_outliner() {
	if (outliner_queued) {
		return; // A click in the outliner is about to be applied to the graph.
	}
	Vector<String> ids = _selected_ids();
	if (ids.is_empty() && !selected_id.is_empty()) {
		ids.push_back(selected_id);
	}
	outliner->deselect_all();
	for (int i = 0; i < outliner->get_item_count(); i++) {
		const String id = _item_id(outliner, i);
		if (!id.is_empty() && ids.has(id)) {
			outliner->select(i, false);
		}
	}
}

// Shift and Ctrl selections arrive one item at a time, so the whole set is applied once, afterwards.
void StudioKimyaNodesPage::_outliner_multi_selected(int p_index, bool p_selected) {
	if (p_selected) {
		outliner_primary = _item_id(outliner, p_index);
	}
	if (!outliner_queued) {
		outliner_queued = true;
		callable_mp(this, &StudioKimyaNodesPage::_apply_outliner_selection).call_deferred();
	}
}

void StudioKimyaNodesPage::_apply_outliner_selection() {
	if (!outliner_queued) {
		return;
	}
	outliner_queued = false;
	Vector<String> ids;
	for (int i = 0; i < outliner->get_item_count(); i++) {
		const String id = _item_id(outliner, i);
		if (!id.is_empty() && outliner->is_selected(i)) {
			ids.push_back(id);
		}
	}
	syncing_selection = true;
	for (int i = 0; i < graph->get_child_count(); i++) {
		if (GraphNode *graph_node = Object::cast_to<GraphNode>(graph->get_child(i))) {
			graph_node->set_selected(ids.has(String(graph_node->get_name())));
		}
	}
	syncing_selection = false;
	overlays_dirty = true;
	_select(ids.has(outliner_primary) ? outliner_primary : (ids.is_empty() ? String() : ids[ids.size() - 1]));
	gizmo.update();
}

void StudioKimyaNodesPage::_outliner_activated(int p_index) {
	const String id = _item_id(outliner, p_index);
	if (!id.is_empty()) {
		_ask_rename(id);
	}
}

void StudioKimyaNodesPage::_outliner_clicked(int p_index, const Vector2 &p_position, int p_button) {
	if (p_button != int(MouseButton::RIGHT) || _item_id(outliner, p_index).is_empty()) {
		return;
	}
	_apply_outliner_selection(); // The right-click may have just changed it; the menu acts on the graph's.
	add_position = (graph->get_scroll_offset() + graph->get_size() * 0.5) / graph->get_zoom() / EDSCALE;
	_show_graph_menu(outliner->get_screen_position() + p_position);
}

// ---------------------------------------------------------------------------------------------
// Graph panel and timeline.

void StudioKimyaNodesPage::_graph_toggle_pressed() {
	graph_visible = !graph_visible;
	_update_graph_panel();
}

// Hiding the graph gives its height back to the viewport; the Keyframes window stays.
void StudioKimyaNodesPage::_update_graph_panel() {
	dock->set_panel_hidden("graph", !graph_visible);
	keyframes->set_graph_shown(graph_visible);
}

void StudioKimyaNodesPage::_layout_changed() {
	graph_visible = !dock->is_panel_hidden("graph");
	keyframes->set_graph_shown(graph_visible);
	overlays_dirty = true;
	_refresh_keys(); // A tab that just came forward.
}

void StudioKimyaNodesPage::reset_layout() {
	dock->reset();
}

// ---------------------------------------------------------------------------------------------
// The margin HUD.

static Button *_hud_button(Control *p_box, const String &p_text, const String &p_tooltip, const Callable &p_callback) {
	Button *button = memnew(Button);
	button->set_text(p_text);
	button->set_tooltip_text(p_tooltip);
	button->set_focus_mode(Control::FOCUS_NONE);
	button->connect(SceneStringName(pressed), p_callback);
	p_box->add_child(button);
	return button;
}

void StudioKimyaNodesPage::_build_hud() {
	VBoxContainer *left = memnew(VBoxContainer);
	VBoxContainer *right = memnew(VBoxContainer);
	hud_left = left;
	hud_right = right;
	for (Control *box : { hud_left, hud_right }) {
		box->hide();
		viewport->add_child(box);
	}
	hud_camera = _hud_button(left, TTR("Cam"), TTR("Camera View / Free Roam (Tab)."), callable_mp(this, &StudioKimyaNodesPage::_hud_camera_pressed));
	hud_camera->set_toggle_mode(true);
	_hud_button(left, TTR("Frame"), TTR("Frame the selection (G)."), callable_mp(this, &StudioKimyaNodesPage::_frame_selected));
	_hud_button(left, TTR("Full"), TTR("Fullscreen preview (F; F or Esc leaves)."), callable_mp(this, &StudioKimyaNodesPage::_toggle_fullscreen));
	hud_grid = memnew(Button);
	hud_grid->set_text(TTR("Grid"));
	hud_grid->set_tooltip_text(TTR("Show the ground grid."));
	hud_grid->set_toggle_mode(true);
	hud_grid->set_pressed_no_signal(true);
	hud_grid->set_focus_mode(Control::FOCUS_NONE);
	hud_grid->connect(SceneStringName(toggled), callable_mp(this, &StudioKimyaNodesPage::_grid_toggled));
	left->add_child(hud_grid);
	hud_snap = memnew(Button);
	hud_snap->set_text(TTR("Snap"));
	hud_snap->set_tooltip_text(TTR("Coarse gizmo steps: 0.25 m and 15 degrees (off: 0.05 m and 5 degrees)."));
	hud_snap->set_toggle_mode(true);
	hud_snap->set_focus_mode(Control::FOCUS_NONE);
	left->add_child(hud_snap);
	hud_status = memnew(Label);
	hud_status->set_custom_minimum_size(Size2(128, 0) * EDSCALE);
	hud_status->set_clip_text(true);
	hud_status->add_theme_color_override(SceneStringName(font_color), Color(1, 1, 1, 0.75));
	right->add_child(hud_status);
}

void StudioKimyaNodesPage::_grid_toggled(bool p_pressed) {
	viewport->set_grid_visible(p_pressed);
}

void StudioKimyaNodesPage::_toggle_fullscreen() {
	_set_fullscreen(!fullscreen);
}

// Moves the viewer out of its window into a host that fills the page, and hides everything else.
void StudioKimyaNodesPage::_set_fullscreen(bool p_fullscreen) {
	if (fullscreen == p_fullscreen) {
		return;
	}
	fullscreen = p_fullscreen;
	if (fullscreen) {
		fullscreen_hidden.clear();
		for (int i = 0; i < get_child_count(); i++) {
			Control *child = Object::cast_to<Control>(get_child(i));
			if (child && child != fullscreen_host && child->is_visible()) {
				child->hide();
				fullscreen_hidden.push_back(child);
			}
		}
		viewer_home = viewport->get_parent();
		viewer_home->remove_child(viewport);
		fullscreen_host->add_child(viewport);
		fullscreen_host->show();
	} else {
		fullscreen_host->hide();
		fullscreen_host->remove_child(viewport);
		viewer_home->add_child(viewport);
		for (Control *child : fullscreen_hidden) {
			child->show();
		}
		fullscreen_hidden.clear();
	}
	// A clean picture: no grid, motion paths, frustums, gizmo or palettes.
	viewport->set_grid_visible(!fullscreen && hud_grid->is_pressed());
	overlay_lines->set_visible(!fullscreen);
	overlays_dirty = true;
	gizmo.update();
	_layout_hud();
	if (fullscreen_callback.is_valid()) {
		fullscreen_callback.call(fullscreen);
	}
}

// Each palette shows only when its margin is wide and tall enough, so it never covers the frame.
void StudioKimyaNodesPage::_layout_hud() {
	if (!hud_left) {
		return;
	}
	if (fullscreen) {
		hud_left->hide();
		hud_right->hide();
		return;
	}
	const Size2 size = viewport->get_size();
	const Rect2 frame = StudioKimyaFrameGuide::fit(size, frame_aspect);
	const real_t margin = frame.position.x;
	for (Control *box : { hud_left, hud_right }) {
		const Size2 wanted = box->get_combined_minimum_size();
		const bool fits = margin >= wanted.x + 4 * EDSCALE && size.y >= wanted.y + 4 * EDSCALE;
		box->set_visible(fits);
		if (fits) {
			const real_t x = box == hud_left ? (margin - wanted.x) * 0.5 : size.x - margin + (margin - wanted.x) * 0.5;
			box->set_position(Point2(x, (size.y - wanted.y) * 0.5).floor());
			box->set_size(wanted);
		}
	}
}

void StudioKimyaNodesPage::_sync_hud() {
	hud_camera->set_pressed_no_signal(camera_view_button->is_pressed());
	keyframes->set_auto_key(auto_key_button->is_pressed());
	const Dictionary node = _node(selected_id);
	static const char *MODES[] = { TTRC("Select"), TTRC("Move"), TTRC("Rotate"), TTRC("Scale") };
	String text = node.is_empty() ? String(TTR("Nothing selected")) : String(node.get("name", selected_id));
	text += "\n" + String(TTRGET(MODES[tool_mode]));
	const Node3D *holder = _selected_holder();
	if (holder) {
		const auto line = [](const char *p_label, const Vector3 &p_value) {
			return vformat("\n%s %s, %s, %s", p_label, String::num(p_value.x, 2), String::num(p_value.y, 2), String::num(p_value.z, 2));
		};
		text += line("P", holder->get_position()) + line("R", holder->get_rotation_degrees()) + line("S", holder->get_scale());
	}
	if (hud_status->get_text() != text) {
		hud_status->set_text(text);
		hud_status->set_tooltip_text(text);
	}
	_layout_hud();
}

void StudioKimyaNodesPage::_hud_camera_pressed() {
	camera_view_button->set_pressed(!camera_view_button->is_pressed());
}

void StudioKimyaNodesPage::_hud_auto_key_pressed() {
	auto_key_button->set_pressed(!auto_key_button->is_pressed());
}

void StudioKimyaNodesPage::_hud_key(const String &p_param) {
	const Dictionary node = _node(selected_id);
	const Dictionary params = node.is_empty() ? Dictionary() : Dictionary(node.get("params", Dictionary()));
	int keyed = 0;
	for (const char *name : { "position", "rotation_deg", "scale" }) {
		if ((p_param.is_empty() || p_param == name) && params.has(name)) {
			_key_toggled(true, name);
			keyed++;
		}
	}
	status_label->set_text(keyed > 0 ? vformat(TTR("Keyed at %s s."), String::num(time, 3)) : String(TTR("Select a node that has that value to key.")));
}

void StudioKimyaNodesPage::_hud_step_key(int p_direction) {
	const Dictionary keyframes = _node(selected_id).get("keyframes", Dictionary());
	const Array names = keyframes.keys();
	double best = 0.0;
	bool found = false;
	for (int n = 0; n < names.size(); n++) {
		const Array keys = keyframes[names[n]];
		for (int k = 0; k < keys.size(); k++) {
			const double at = Dictionary(keys[k]).get("t", 0.0);
			// Half a frame apart at least: the playhead only stops on whole frames.
			if ((at - time) * p_direction > 0.5 / fps && (!found || (at - best) * p_direction < 0.0)) {
				best = at;
				found = true;
			}
		}
	}
	if (found) {
		_seek(best);
	} else {
		status_label->set_text(TTR("No keyframe that way on the selected node."));
	}
}

void StudioKimyaNodesPage::_refresh_keys() {
	const double duration = shot.is_empty() ? 5.0 : double(shot["duration"]);
	keyframes->set_data(shot, shot_path, selected_id, duration, fps, time);
}

// The Keyframes panel edited the shot's keys.
void StudioKimyaNodesPage::_keys_changed() {
	_set_dirty();
	_apply_time();
	_refresh_key_buttons();
	_queue_inspector();
}

void StudioKimyaNodesPage::_set_status(const String &p_text) {
	status_label->set_text(p_text);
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
	} else if (type == "video_plane") {
		summary = String(params.get("video_path", "")).get_file();
	} else if (type == "image_plane" || type == "image_overlay") {
		summary = String(params.get("texture_path", "")).get_file();
	} else if (type == "render") {
		summary = TTR("Output");
	}
	if (int(p_node.get("animate_on_n", 1)) > 1) {
		summary += vformat(TTR(" (on %ds)"), int(p_node["animate_on_n"]));
	}
	return summary.is_empty() ? String(" ") : summary;
}

void StudioKimyaNodesPage::_rebuild_graph() {
	// What stays selected across the rebuild: a paste's new nodes, else the current selection when it still holds
	// the inspected node, else just that node.
	Vector<String> selection = pending_selection.is_empty() ? _selected_ids() : pending_selection;
	pending_selection.clear();
	if (!selection.has(selected_id)) {
		selection.clear();
		if (!selected_id.is_empty()) {
			selection.push_back(selected_id);
		}
	}
	syncing_selection = true;
	graph->clear_connections();
	for (int i = graph->get_child_count() - 1; i >= 0; i--) {
		if (GraphNode *old = Object::cast_to<GraphNode>(graph->get_child(i))) {
			graph->remove_child(old); // Removed first so a new node can take its name at once.
			old->queue_free();
		}
	}
	if (shot.is_empty()) {
		syncing_selection = false;
		_rebuild_outliner();
		return;
	}
	const Array nodes = shot["nodes"];
	for (int i = 0; i < nodes.size(); i++) {
		const Dictionary node = nodes[i];
		const String id = node["id"];
		const String type = node["type"];
		GraphNode *graph_node = memnew(GraphNode);
		graph_node->set_name(id);
		graph_node->set_title(vformat("%s  (%s)", String(node.get("name", id)), StudioKimyaGraph::get_type_label(type)) + (StudioKimyaGraph::is_hidden(node) ? String("  ") + TTR("[hidden]") : String()));
		if (StudioKimyaGraph::is_hidden(node)) {
			graph_node->set_modulate(Color(1, 1, 1, 0.45)); // Dimmed: left out of the viewer and renders.
		}
		const Array position = node["position"];
		graph_node->set_position_offset(Vector2(position[0], position[1]) * EDSCALE);
		const int inputs = StudioKimyaGraph::get_input_count(type);
		const int rows = MAX(1, inputs);
		for (int r = 0; r < rows; r++) {
			Label *label = memnew(Label);
			label->set_text(type == "merge" ? vformat(TTR("In %d"), r + 1) + (r == 0 ? "   " + TTR("Out") : String()) : _node_summary(node));
			graph_node->add_child(label);
		}
		const Color color = studio_kimya_type_color(type);
		graph_node->add_theme_style_override("titlebar", _title_style(color, false));
		graph_node->add_theme_style_override("titlebar_selected", _title_style(color, true));
		for (int r = 0; r < rows; r++) {
			graph_node->set_slot(r, r < inputs, 0, color, r == 0 && StudioKimyaGraph::has_output(type), 0, color);
		}
		graph_node->connect(SNAME("dragged"), callable_mp(this, &StudioKimyaNodesPage::_node_dragged).bind(id));
		graph_node->connect(SceneStringName(gui_input), callable_mp(this, &StudioKimyaNodesPage::_graph_node_input).bind(id));
		graph->add_child(graph_node);
		if (selection.has(id)) {
			graph_node->set_selected(true);
		}
	}
	const Array links = shot["connections"];
	for (int i = 0; i < links.size(); i++) {
		const Dictionary connection = links[i];
		graph->connect_node(String(connection["from"]), 0, String(connection["to"]), int(connection["to_port"]));
	}
	syncing_selection = false;
	overlays_dirty = true;
	_rebuild_outliner();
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
	overlays_dirty = true;
	if (syncing_selection) {
		return;
	}
	if (GraphNode *graph_node = Object::cast_to<GraphNode>(p_node)) {
		_select(graph_node->get_name());
		_sync_outliner();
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
	Vector<String> ids;
	for (int i = 0; i < p_nodes.size(); i++) {
		ids.push_back(p_nodes[i]);
	}
	_delete_nodes(ids);
}

void StudioKimyaNodesPage::_select(const String &p_id) {
	if (p_id == selected_id) {
		return;
	}
	selected_id = p_id;
	overlays_dirty = true;
	_sync_outliner();
	_queue_inspector();
	_refresh_keys();
}

void StudioKimyaNodesPage::_graph_changed() {
	_rebuild_graph();
	_rebuild_scene();
	_queue_inspector();
	_refresh_keys();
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
	// The overlays lay themselves out inside this rectangle of the viewer (see StudioKimyaText::apply_overlay).
	Viewport *scene_view = viewport->get_camera()->get_viewport();
	const Size2 view_size = scene_view->get_visible_rect().size;
	const Rect2 frame = StudioKimyaFrameGuide::fit(view_size, frame_aspect);
	scene_view->set_meta("kimya_frame", frame);
	frame_guide->set_frame(frame_aspect, camera_view_button->is_pressed());
	_layout_hud();
	if (live.root) {
		StudioKimyaGraph::apply(shot, live, time, fps);
	}
	Transform3D view;
	real_t fov = 40.0;
	if (camera_view_button->is_pressed() && _camera_pose(_view_camera_id(), view, fov)) {
		view_fov = fov;
		// The camera keeps its height, so in a panel taller than the frame it has to see more.
		if (frame.size.y > 0 && view_size.y > frame.size.y + 0.5) {
			fov = Math::rad_to_deg(2.0 * Math::atan(Math::tan(Math::deg_to_rad(double(fov)) * 0.5) * view_size.y / frame.size.y));
		}
		viewport->set_camera_override(view, fov);
	} else if (viewport->is_camera_overridden()) {
		viewport->clear_camera_override();
	}
	overlays_dirty = true;
}

// A camera node's pose in the world: from its built node (so upstream Transforms count), else from its parameters.
bool StudioKimyaNodesPage::_camera_pose(const String &p_id, Transform3D &r_transform, real_t &r_fov) const {
	const Dictionary node = _node(p_id);
	if (node.is_empty() || String(node["type"]) != "camera") {
		return false;
	}
	if (live.nodes.has(p_id) && !live.nodes[p_id].is_empty() && live.nodes[p_id][0]->is_inside_tree()) {
		const Node3D *holder = live.nodes[p_id][0];
		const Camera3D *camera = Object::cast_to<Camera3D>(holder->get_node_or_null(NodePath("Camera")));
		r_transform = holder->get_global_transform();
		r_fov = camera ? camera->get_fov() : real_t(40.0);
	} else {
		StudioKimyaGraph::camera_pose(shot, node, time, fps, r_transform, r_fov);
	}
	r_transform.basis.orthonormalize(); // A scaling Transform upstream mustn't skew the view.
	return true;
}

String StudioKimyaNodesPage::_view_camera_id() const {
	if (live.camera) {
		return live.camera_node;
	}
	if (String(_node(selected_id).get("type", String())) == "camera") {
		return selected_id;
	}
	const Array nodes = shot.get("nodes", Array());
	for (int i = 0; i < nodes.size(); i++) {
		const Dictionary node = nodes[i];
		if (String(node["type"]) == "camera") {
			return node["id"];
		}
	}
	return String();
}

// Camera icons and view frustums (Free Roam only), and the dotted motion path of each selected node that has two or
// more position keys.
void StudioKimyaNodesPage::_update_overlays() {
	overlays_dirty = false;
	Ref<ImmediateMesh> mesh = overlay_lines->get_mesh();
	mesh->clear_surfaces();
	Vector<Vector3> points;
	Vector<Color> colors;
	const auto line = [&](const Vector3 &p_a, const Vector3 &p_b, const Color &p_color) {
		points.push_back(p_a);
		points.push_back(p_b);
		colors.push_back(p_color);
		colors.push_back(p_color);
	};

	const Array nodes = shot.get("nodes", Array());
	Vector<String> selection = _selected_ids();
	if (!selected_id.is_empty() && !selection.has(selected_id)) {
		selection.push_back(selected_id);
	}

	if (!camera_view_button->is_pressed()) {
		const real_t aspect = frame_aspect;
		const String view_camera = _view_camera_id();
		for (int i = 0; i < nodes.size(); i++) {
			const Dictionary node = nodes[i];
			const String id = node["id"];
			Transform3D pose;
			real_t fov = 40.0;
			if (String(node["type"]) != "camera" || StudioKimyaGraph::is_hidden(node) || !_camera_pose(id, pose, fov)) {
				continue;
			}
			const Color color = selection.has(id) ? Color(1.0, 0.85, 0.2) : (id == view_camera ? Color(0.9, 0.6, 0.2) : Color(0.55, 0.55, 0.6));
			// The body: a box behind the eye.
			Vector3 body[8];
			for (int c = 0; c < 8; c++) {
				body[c] = pose.xform(Vector3((c & 1) ? 0.12 : -0.12, (c & 2) ? 0.09 : -0.09, (c & 4) ? 0.36 : 0.08));
			}
			for (int c = 0; c < 8; c++) {
				for (int axis = 1; axis <= 4; axis *= 2) {
					if (!(c & axis)) {
						line(body[c], body[c | axis], color);
					}
				}
			}
			// The view frustum 2 m out, with a triangle marking its top.
			const real_t depth = 2.0;
			const real_t half_height = depth * Math::tan(Math::deg_to_rad(fov) * real_t(0.5));
			const real_t half_width = half_height * aspect;
			const Vector3 eye = pose.origin;
			const Vector3 corners[4] = {
				pose.xform(Vector3(-half_width, half_height, -depth)),
				pose.xform(Vector3(half_width, half_height, -depth)),
				pose.xform(Vector3(half_width, -half_height, -depth)),
				pose.xform(Vector3(-half_width, -half_height, -depth)),
			};
			for (int c = 0; c < 4; c++) {
				line(eye, corners[c], color);
				line(corners[c], corners[(c + 1) % 4], color);
			}
			const Vector3 tip = pose.xform(Vector3(0, half_height * real_t(1.3), -depth));
			line(corners[0], tip, color);
			line(tip, corners[1], color);
		}
	}

	// Light beams and ranges, read from the built lights so animation and modifiers show. Camera View keeps the
	// picture clean and shows only the selected light's.
	for (int i = 0; i < nodes.size(); i++) {
		const Dictionary node = nodes[i];
		const String id = node["id"];
		if (String(node["type"]) != "light" || StudioKimyaGraph::is_hidden(node) || !live.nodes.has(id) || (camera_view_button->is_pressed() && !selection.has(id))) {
			continue;
		}
		const Color color = selection.has(id) ? Color(1.0, 0.85, 0.2) : Color(0.75, 0.75, 0.5);
		for (Node3D *holder : live.nodes[id]) {
			const Light3D *light = Object::cast_to<Light3D>(holder->get_node_or_null(NodePath("Light")));
			if (!light || !holder->is_inside_tree()) {
				continue;
			}
			const Transform3D pose = holder->get_global_transform().orthonormalized();
			// A circle in the plane of two local axes, p_along down the light's -Z.
			const auto circle = [&](int p_u, int p_v, real_t p_radius, real_t p_along) {
				Vector3 last;
				for (int s = 0; s <= 48; s++) {
					const real_t a = real_t(Math::TAU) * s / 48;
					Vector3 point(0, 0, -p_along);
					point[p_u] += Math::cos(a) * p_radius;
					point[p_v] += Math::sin(a) * p_radius;
					point = pose.xform(point);
					if (s > 0) {
						line(last, point, color);
					}
					last = point;
				}
			};
			if (Object::cast_to<DirectionalLight3D>(light)) {
				// A sun disc and parallel rays with arrow heads, pointing the way the light travels.
				circle(0, 1, 0.3, 0);
				for (int r = 0; r < 5; r++) {
					const Vector3 at = r == 4 ? Vector3() : Vector3((r & 1) ? 0.3 : -0.3, (r & 2) ? 0.3 : -0.3, 0) * 0.75;
					const Vector3 end = at + Vector3(0, 0, -1.6);
					line(pose.xform(at), pose.xform(end), color);
					for (const Vector3 &barb : { Vector3(0.08, 0, 0.2), Vector3(-0.08, 0, 0.2), Vector3(0, 0.08, 0.2), Vector3(0, -0.08, 0.2) }) {
						line(pose.xform(end), pose.xform(end + barb), color);
					}
				}
				continue;
			}
			const real_t range = light->get_param(Light3D::PARAM_RANGE);
			if (Object::cast_to<SpotLight3D>(light)) {
				const real_t angle = Math::deg_to_rad(real_t(light->get_param(Light3D::PARAM_SPOT_ANGLE))); // Half the cone.
				const real_t along = range * Math::cos(angle);
				const real_t radius = range * Math::sin(angle);
				circle(0, 1, radius, along);
				for (int s = 0; s < 8; s++) {
					const real_t a = real_t(Math::TAU) * s / 8;
					line(pose.origin, pose.xform(Vector3(Math::cos(a) * radius, Math::sin(a) * radius, -along)), color);
				}
				line(pose.origin, pose.xform(Vector3(0, 0, -range)), color);
			} else {
				circle(0, 1, range, 0);
				circle(0, 2, range, 0);
				circle(1, 2, range, 0);
			}
		}
	}

	for (const String &id : selection) {
		const Dictionary node = _node(id);
		const Variant keys_value = Dictionary(node.get("keyframes", Dictionary())).get("position", Variant());
		if (keys_value.get_type() != Variant::ARRAY || Array(keys_value).size() < 2) {
			continue;
		}
		const Array keys = keys_value;
		// Keys are in the parent's space.
		Transform3D parent;
		if (live.nodes.has(id) && !live.nodes[id].is_empty()) {
			const Node3D *up = live.nodes[id][0]->get_parent_node_3d();
			if (up && up->is_inside_tree()) {
				parent = up->get_global_transform();
			}
		}
		const auto position_at = [&](double p_time) {
			Vector<double> c;
			_number_comps(StudioKimyaGraph::sample_curve(keys, p_time), c);
			return c.size() >= 3 ? parent.xform(Vector3(c[0], c[1], c[2])) : parent.origin;
		};
		const double from = Dictionary(keys[0]).get("t", 0.0);
		const double to = Dictionary(keys[keys.size() - 1]).get("t", 0.0);
		const int steps = 160;
		for (int s = 0; s < steps; s += 2) { // Every other piece: a dotted line.
			line(position_at(from + (to - from) * s / steps), position_at(from + (to - from) * (s + 1) / steps), Color(0.3, 0.95, 1.0));
		}
		for (int k = 0; k < keys.size(); k++) {
			const Vector3 at = position_at(Dictionary(keys[k]).get("t", 0.0));
			const Color color(1.0, 0.8, 0.35);
			line(at - Vector3(0.07, 0, 0), at + Vector3(0.07, 0, 0), color);
			line(at - Vector3(0, 0.07, 0), at + Vector3(0, 0.07, 0), color);
			line(at - Vector3(0, 0, 0.07), at + Vector3(0, 0, 0.07), color);
		}
	}

	if (points.is_empty()) {
		return;
	}
	mesh->surface_begin(Mesh::PRIMITIVE_LINES);
	for (int i = 0; i < points.size(); i++) {
		mesh->surface_set_color(colors[i]);
		mesh->surface_add_vertex(points[i]);
	}
	mesh->surface_end();
}

void StudioKimyaNodesPage::_seek(double p_time) {
	const double duration = shot.is_empty() ? 0.0 : double(shot["duration"]);
	time = CLAMP(Math::floor(p_time * fps + 1e-6) / fps, 0.0, duration);
	play_clock = time;
	mixer->stop(); // Playback starts it again at the new place.
	_apply_time();
	_update_time_ui();
	_refresh_key_buttons();
	if (!playing) {
		_queue_inspector(); // Fields show the values at the new time.
	}
}

// Left / Right: exactly one frame at the playback rate (_seek keeps it inside the shot).
void StudioKimyaNodesPage::_step_frame(int p_direction) {
	if (shot.is_empty()) {
		return;
	}
	const double current = playing ? play_clock : time;
	_seek((Math::round(current * fps) + p_direction) / fps);
}

void StudioKimyaNodesPage::_play_pressed() {
	if (shot.is_empty()) {
		return;
	}
	playing = !playing;
	play_clock = time;
	keyframes->set_playing(playing);
	if (!playing) {
		mixer->stop();
		_queue_inspector();
		_refresh_keys();
	}
}

void StudioKimyaNodesPage::_stop_pressed() {
	playing = false;
	keyframes->set_playing(false);
	_seek(0.0);
}

void StudioKimyaNodesPage::_update_time_ui() {
	_refresh_keys();
}

void StudioKimyaNodesPage::_camera_view_toggled(bool p_pressed) {
	_apply_time();
	if (p_pressed && _view_camera_id().is_empty()) {
		status_label->set_text(TTR("Camera View: the shot has no Camera node yet."));
	}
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
	StudioTheme::make_header(label);
	p_parent->add_child(memnew(HSeparator));
	p_parent->add_child(label);
	return label;
}

void StudioKimyaNodesPage::_rebuild_inspector() {
	inspector_queued = false;
	if (StudioDragNumber::is_dragging_any()) {
		inspector_waiting = true; // Never pull a box out from under the pointer.
		return;
	}
	key_buttons.clear();
	video_progress = nullptr;
	video_status = nullptr;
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
	StudioTheme::make_meta(title); // The node ID.
	inspector->add_child(title);
	_add_field(inspector, "node", "name", node["name"], node, node, false);
	_add_field(inspector, "node", "animate_on_n", node["animate_on_n"], node, node, false);
	if (type != "render") {
		_add_field(inspector, "node", "hidden", StudioKimyaGraph::is_hidden(node), node, node, false);
	}

	const Dictionary params = node["params"];
	const bool image_node = type == "image_plane" || type == "image_overlay";
	if (type == "video_plane") {
		_build_video_inspector(node);
	} else if (image_node) {
		_build_image_inspector(node);
	} else if (!params.is_empty()) {
		_heading(inspector, TTR("Parameters"));
	}
	const Array keys = (type == "video_plane" || image_node) ? Array() : params.keys();
	for (int i = 0; i < keys.size(); i++) {
		const String key = keys[i];
		if (key == "moves" || key == "cues") {
			continue;
		}
		if (type == "light") {
			const String light_type = params.get("light_type", "directional");
			if ((key == "spot_angle" && light_type != "spot") || ((key == "range" || key == "god_ray" || key == "ray_opacity") && light_type == "directional")) {
				continue;
			}
		}
		const bool animation = type == "character" && key == StudioKimyaGraph::ANIMATION_PARAM;
		_add_field(inspector, "param", key, _base_value(node, key), node, params, animation || StudioKimyaGraph::is_animatable_param(key, params[key]));
		const int animation_key = animation ? StudioKimyaGraph::find_key(node, key, time) : -1;
		if (animation_key >= 0) {
			const Array animation_keys = Dictionary(node["keyframes"])[key];
			CheckBox *restart = memnew(CheckBox);
			restart->set_text(TTR("Restart frames at this key"));
			restart->set_tooltip_text(TTR("On: the animation starts from its first frame here. Off: the frames run on from the last restart."));
			restart->set_pressed_no_signal(Dictionary(animation_keys[animation_key]).get("restart_frame", true));
			restart->connect(SceneStringName(toggled), callable_mp(this, &StudioKimyaNodesPage::_animation_restart_toggled));
			inspector->add_child(restart);
		}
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

	if (type == "render") {
		Label *hint = memnew(Label);
		hint->set_text(TTR("The scene connected here is what the viewer shows and Deliver renders. The first Camera upstream is the render camera."));
		hint->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
		inspector->add_child(hint);
	}
	StudioUI::strip_focus_rings(inspector); // Rebuilt controls get no blue focus border either.
}

PackedStringArray StudioKimyaNodesPage::_choices_for(const String &p_key, const Dictionary &p_node, const Dictionary &p_owner) const {
	PackedStringArray choices = StudioKimyaGraph::get_param_choices(p_key);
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
	} else if (p_key == "pivot" && String(p_node.get("type", "")) == "image_plane") {
		choices = PackedStringArray({ "center", "bottom_center" }); // Transform's pivot is a vector: no choices.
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
	} else if (p_key == "font") {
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
	} else if (p_key == "target" && String(p_node.get("type", "")) == "balloon") {
		choices.push_back("");
		const Array nodes = shot["nodes"];
		for (int i = 0; i < nodes.size(); i++) {
			const String id = Dictionary(nodes[i])["id"];
			if (id != selected_id) {
				choices.push_back(id);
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
	if (p_param == StudioKimyaGraph::ANIMATION_PARAM && String(p_node.get("type", String())) == "character") {
		double elapsed = 0.0;
		return StudioKimyaGraph::animation_at(p_node, time, fps, elapsed);
	}
	const Dictionary keyframes = p_node.get("keyframes", Dictionary());
	const Variant keys = keyframes.get(p_param, Variant());
	if (keys.get_type() == Variant::ARRAY && !Array(keys).is_empty()) {
		return StudioKimyaGraph::sample_curve(keys, time); // The curve where the playhead is.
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
	const Array list = Dictionary(node["params"]).get("moves", Array());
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

	PackedStringArray choices = _choices_for(p_key, p_node, p_owner);
	if (p_key == StudioKimyaGraph::ANIMATION_PARAM && !choices.is_empty() && !choices.has(String(p_value))) {
		choices.push_back(String(p_value)); // A keyed name the character no longer lists.
	}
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
	} else if ((p_key == "color" || p_key == "tint" || p_key.ends_with("_color")) && _number_comps(p_value, comps) && comps.size() >= 3) {
		ColorPickerButton *picker = memnew(ColorPickerButton);
		picker->set_pick_color(_variant_color(p_value));
		picker->set_edit_alpha(true);
		picker->set_h_size_flags(SIZE_EXPAND_FILL);
		picker->connect("color_changed", callable_mp(this, &StudioKimyaNodesPage::_field_color).bind(p_scope, p_key));
		row->add_child(picker);
	} else if (_number_comps(p_value, comps)) {
		// What a double-click returns to: a new node's (or move's) own value.
		Variant fallback;
		if (p_scope == "param") {
			fallback = Dictionary(StudioKimyaGraph::default_node(p_node.get("type", String()), "default").get("params", Dictionary())).get(p_key, Variant());
		} else if (p_scope == "node") {
			fallback = p_key == "animate_on_n" ? Variant(1) : Variant();
		} else {
			fallback = StudioKimyaGraph::default_camera_move(0.0).get(p_key, Variant());
		}
		Vector<double> defaults;
		const bool has_defaults = _number_comps(fallback, defaults) && defaults.size() == comps.size();
		for (int c = 0; c < comps.size(); c++) {
			StudioDragNumber *spin = memnew(StudioDragNumber);
			const String node_type = p_node.get("type", String());
			const bool unit_opacity = p_key == "opacity" && (node_type == "image_plane" || node_type == "image_overlay");
			spin->set_min(p_key == "animate_on_n" ? 1 : (p_key == "component" || p_key == "frame" ? -1 : (unit_opacity || p_key == "emission_energy" ? 0 : -100000)));
			spin->set_max(p_key == "animate_on_n" ? 12 : (p_key == "component" ? 3 : (unit_opacity ? 1 : (p_key == "emission_energy" ? 8 : 100000))));
			spin->set_step(_is_int_key(p_key) ? 1.0 : 0.01);
			spin->set_value_no_signal(comps[c]);
			if (has_defaults) {
				spin->set_default_value(defaults[c]);
			}
			if (p_key.ends_with("_deg") || p_key == "fov" || p_key == "spot_angle") {
				spin->set_drag_speed(0.5); // Degrees per pixel: 0.01 would crawl.
			} else if (p_key == "font_size") {
				spin->set_drag_speed(1.0);
			}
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
		} else if (p_key == "hidden") {
			rebuild = true; // A hidden camera can't be the render camera; the cards dim.
			_rebuild_graph();
		}
	} else if (p_scope == "param") {
		Dictionary params = node["params"];
		const bool animatable = StudioKimyaGraph::is_animatable_param(p_key, params.get(p_key, p_value));
		const bool animation = type == "character" && p_key == StudioKimyaGraph::ANIMATION_PARAM;
		const bool keyed = (animatable || animation) && (auto_key_button->is_pressed() || StudioKimyaGraph::has_keys(node, p_key));
		if (keyed) {
			StudioKimyaGraph::set_key(node, p_key, time, p_value);
		} else {
			params[p_key] = p_value;
		}
		rebuild = !animatable && !(animation && keyed);
		refresh_inspector = animation; // The restart box and the keyed colour.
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
		Array list = Dictionary(node["params"]).get("moves", Array());
		if (index < 0 || index >= list.size()) {
			return;
		}
		Dictionary item = list[index];
		item[p_key] = p_value;
	}
	_set_dirty();
	if (rebuild) {
		_rebuild_scene();
	} else {
		_apply_time();
	}
	_refresh_key_buttons();
	_refresh_keys();
	if (refresh_inspector) {
		_queue_inspector();
	}
}

void StudioKimyaNodesPage::_animation_restart_toggled(bool p_pressed) {
	const Dictionary node = _node(selected_id);
	const int index = node.is_empty() ? -1 : StudioKimyaGraph::find_key(node, StudioKimyaGraph::ANIMATION_PARAM, time);
	if (index < 0) {
		return;
	}
	const Array keys = Dictionary(node["keyframes"])[StudioKimyaGraph::ANIMATION_PARAM];
	Dictionary key = keys[index]; // Shared with the shot.
	key["restart_frame"] = p_pressed;
	_set_dirty();
	_apply_time();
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
	keyframes->set_param(p_param);
	_set_dirty();
	_apply_time();
	_refresh_keys();
	_queue_inspector();
}

void StudioKimyaNodesPage::_refresh_key_buttons() {
	const Dictionary node = _node(selected_id);
	for (const KeyValue<String, Button *> &E : key_buttons) {
		E.value->set_pressed_no_signal(StudioKimyaGraph::find_key(node, E.key, time) >= 0);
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
	move["fov"] = viewport->is_camera_overridden() ? double(view_fov) : double(viewport->get_camera()->get_fov());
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
	_refresh_keys();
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

void StudioKimyaNodesPage::_choose_video_pressed() {
	video_dialog->popup_file_dialog();
}

// The VideoPlane's parameters in groups. The start marker and entry time are set in the trim dialog.
void StudioKimyaNodesPage::_build_video_inspector(const Dictionary &p_node) {
	const Dictionary params = p_node["params"];
	const auto field = [&](const String &p_key) {
		if (params.has(p_key)) {
			_add_field(inspector, "param", p_key, _base_value(p_node, p_key), p_node, params, StudioKimyaGraph::is_animatable_param(p_key, params[p_key]));
		}
	};
	Button *choose = memnew(Button);
	choose->set_text(TTR("Choose Video..."));
	choose->set_tooltip_text(TTR(".ogv plays as it is; .mp4, .mov and .webm are converted with FFmpeg into res://renders/video_cache."));
	choose->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaNodesPage::_choose_video_pressed));
	inspector->add_child(choose);
	field("video_path");
	Button *audio = memnew(Button);
	audio->set_text(TTR("Add Audio to Timeline"));
	audio->set_tooltip_text(TTR("Takes the video's audio out with FFmpeg and puts it on an audio track, in step with this shot's clip."));
	audio->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaNodesPage::_add_video_audio_pressed));
	inspector->add_child(audio);

	Button *match = memnew(Button);
	match->set_text(TTR("Match Video Resolution"));
	match->set_tooltip_text(TTR("Sizes the plane from the video's pixels (1000 px = 1 m) and makes its scale even, so nothing is stretched."));
	match->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaNodesPage::_match_video_resolution));
	inspector->add_child(match);

	Button *trim = memnew(Button);
	trim->set_text(TTR("Trim and Configure Video..."));
	trim->set_custom_minimum_size(Size2(0, 36) * EDSCALE);
	trim->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaNodesPage::_open_video_trim));
	inspector->add_child(trim);

	const Node3D *holder = _selected_holder();
	const StudioKimyaVideoPlane *plane = holder ? Object::cast_to<StudioKimyaVideoPlane>(holder->get_node_or_null(NodePath("Video"))) : nullptr;
	const double length = plane ? plane->get_length() : 0.0;
	const double in = MAX(0.0, double(_base_value(p_node, "in_offset_sec")));
	const double entry = double(_base_value(p_node, "start_time_sec"));
	double end = in + MAX(0.0, double(shot["duration"]) - entry) * double(_base_value(p_node, "speed"));
	if (length > 0.0) {
		end = MIN(end, length);
	}
	Label *summary = memnew(Label);
	summary->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	summary->set_text(vformat(TTR("Start %s s, end %s s, video %s s."), String::num(in, 2), String::num(end, 2), length > 0.0 ? String::num(length, 2) : String("?")));
	inspector->add_child(summary);

	video_status = memnew(Label);
	video_status->hide();
	inspector->add_child(video_status);
	video_progress = memnew(ProgressBar);
	video_progress->hide();
	inspector->add_child(video_progress);
	_update_video_progress();

	_heading(inspector, TTR("Timing and Playback"));
	field("speed");
	field("loop");

	_heading(inspector, TTR("3D Plane and Framing"));
	field("width_m");
	field("billboard");
	field("position");
	field("rotation_deg");
	field("scale");

	_heading(inspector, TTR("Appearance"));
	field("opacity");
	CheckBox *lit = memnew(CheckBox);
	lit->set_text(TTR("Affected by Lights & Shadows"));
	lit->set_tooltip_text(TTR("On: scene lights fall on the plane and it casts and receives shadows. Off: the video shows as it is."));
	lit->set_pressed_no_signal(bool(params.get("shaded", false)));
	lit->connect(SceneStringName(toggled), callable_mp(this, &StudioKimyaNodesPage::_lit_toggled));
	inspector->add_child(lit);
}

void StudioKimyaNodesPage::_lit_toggled(bool p_pressed) {
	_write_value("param", "shaded", p_pressed);
}

void StudioKimyaNodesPage::_choose_image_pressed() {
	image_dialog->popup_file_dialog();
}

// Pictures from outside the project are copied into res://assets/imported; the node keeps the res:// path.
void StudioKimyaNodesPage::_image_chosen(const String &p_path) {
	String error;
	const String path = StudioKimyaProject::import_media(p_path, error, String());
	if (path.is_empty()) {
		status_label->set_text(error);
		return;
	}
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->scan_changes();
	}
	_write_value("param", "texture_path", path);
	_queue_inspector();
}

// The ImagePlane's and ImageOverlay's parameters in groups.
void StudioKimyaNodesPage::_build_image_inspector(const Dictionary &p_node) {
	const Dictionary params = p_node["params"];
	const bool plane = String(p_node.get("type", String())) == "image_plane";
	const auto field = [&](const String &p_key) {
		if (params.has(p_key)) {
			_add_field(inspector, "param", p_key, _base_value(p_node, p_key), p_node, params, StudioKimyaGraph::is_animatable_param(p_key, params[p_key]));
		}
	};
	Button *browse = memnew(Button);
	browse->set_text(TTR("Browse..."));
	browse->set_tooltip_text(TTR("Choose a .png, .jpg or .webp. A file from outside the project is copied into res://assets/imported."));
	browse->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaNodesPage::_choose_image_pressed));
	inspector->add_child(browse);
	field("texture_path");
	if (plane) {
		Button *match = memnew(Button);
		match->set_text(TTR("Match Image Resolution"));
		match->set_tooltip_text(TTR("Sizes the plane from the image's pixels (1000 px = 1 m), keeping its shape, and makes its scale even, so nothing is stretched."));
		match->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaNodesPage::_match_image_resolution));
		inspector->add_child(match);

		_heading(inspector, TTR("3D Plane and Framing"));
		field("width_m");
		field("height_m");
		field("pivot");
		field("billboard_mode");
		field("double_sided");
		field("position");
		field("rotation_deg");
		field("scale");

		_heading(inspector, TTR("Appearance"));
		field("opacity");
		field("tint");
		field("emission_color");
		field("emission_energy");

		_heading(inspector, TTR("Lighting and Sampling"));
		CheckBox *lit = memnew(CheckBox);
		lit->set_text(TTR("Affected by Lights & Shadows"));
		lit->set_tooltip_text(TTR("On: scene lights fall on the plane. Off: the image shows as it is and casts no shadow. A lit plane casts a shadow only with Alpha Cut: discard."));
		lit->set_pressed_no_signal(bool(params.get("shaded", true)));
		lit->connect(SceneStringName(toggled), callable_mp(this, &StudioKimyaNodesPage::_lit_toggled));
		inspector->add_child(lit);
		field("alpha_cut");
		field("filter_nearest");
		field("flip_h");
		field("flip_v");
	} else {
		_heading(inspector, TTR("Placement in the Frame"));
		field("fit_mode");
		field("offset_px");
		field("scale");
		field("rotation_deg");
		field("z_order");

		_heading(inspector, TTR("Appearance"));
		field("opacity");
		field("tint");
		field("filter_nearest");
		Label *hint = memnew(Label);
		hint->set_text(TTR("Drawn flat inside the 16:9 frame, over the 3D scene. Pixels count a 1080-line frame. Text overlays use layers 1 to 3."));
		hint->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
		StudioTheme::make_meta(hint);
		inspector->add_child(hint);
	}
}

void StudioKimyaNodesPage::_match_image_resolution() {
	const Dictionary node = _node(selected_id);
	if (node.is_empty()) {
		return;
	}
	const Size2i pixels = StudioKimyaGraph::get_image_size(String(_base_value(node, "texture_path")));
	if (pixels.x <= 0 || pixels.y <= 0) {
		status_label->set_text(TTR("The image's size isn't known: choose an image first."));
		return;
	}
	// Width and height both follow the pixels, so the plane keeps the image's shape; only an uneven scale can stretch it.
	const Variant scale_value = _base_value(node, "scale");
	if (scale_value.get_type() == Variant::ARRAY) {
		const Array scale = scale_value;
		if (scale.size() >= 3 && !(Math::is_equal_approx(double(scale[0]), double(scale[1])) && Math::is_equal_approx(double(scale[0]), double(scale[2])))) {
			_write_value("param", "scale", _vec_array(Vector3(scale[0], scale[0], scale[0])));
		}
	}
	_write_value("param", "width_m", pixels.x / 1000.0);
	_write_value("param", "height_m", pixels.y / 1000.0);
	_queue_inspector();
	status_label->set_text(vformat(TTR("Matched %d x %d px."), pixels.x, pixels.y));
}

void StudioKimyaNodesPage::_open_video_trim() {
	const Dictionary node = _node(selected_id);
	if (node.is_empty()) {
		return;
	}
	Dictionary values;
	for (const char *param : { "video_path", "in_offset_sec", "start_time_sec", "speed", "loop", "width_m", "billboard", "opacity", "shaded" }) {
		values[param] = _base_value(node, param);
	}
	video_trim->open_for(values, double(shot["duration"]));
}

void StudioKimyaNodesPage::_video_edited(const String &p_param, const Variant &p_value) {
	if (p_param == "match_resolution") {
		_match_video_resolution();
	} else {
		_write_value("param", p_param, p_value);
	}
	_queue_inspector(); // Its summary.
}

void StudioKimyaNodesPage::_update_video_progress() {
	if (!video_progress || !video_status) {
		return;
	}
	const String source = Dictionary(_node(selected_id).get("params", Dictionary())).get("video_path", String());
	const bool converting = StudioKimyaVideo::is_converting(source);
	video_status->set_visible(converting);
	video_progress->set_visible(converting);
	if (converting) {
		const float done = StudioKimyaVideo::get_progress(source);
		video_status->set_text(TTR("Converting video..."));
		video_progress->set_indeterminate(done < 0.0f);
		video_progress->set_value(MAX(done, 0.0f) * 100.0f);
	}
}

void StudioKimyaNodesPage::_video_chosen(const String &p_path) {
	_write_value("param", "video_path", ProjectSettings::get_singleton()->localize_path(p_path));
	_queue_inspector();
}

void StudioKimyaNodesPage::open_shot(const String &p_path, const String &p_clip_id, double p_time) {
	if (p_path != shot_path) {
		if (dirty) {
			EditorNode::get_singleton()->show_warning(vformat(TTR("%s has unsaved edits. Save All (Ctrl+S) first, then open the other shot."), shot_path));
			return;
		}
		_load_shot(p_path);
	}
	opened_clip = p_clip_id;
	if (p_time >= 0.0 && shot_path == p_path) {
		_seek(p_time); // The frame the Timeline's playhead was on.
	}
}

void StudioKimyaNodesPage::new_shot_with_media(const String &p_path) {
	if (dirty) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("%s has unsaved edits. Save All (Ctrl+S) first, then send the file again."), shot_path));
		return;
	}
	const String path = create_shot();
	if (path.is_empty()) {
		return;
	}
	_load_shot(path);
	const bool is_image = StudioKimyaProject::is_image_file(p_path);
	add_position = (graph->get_scroll_offset() + graph->get_size() * 0.5) / graph->get_zoom() / EDSCALE;
	_add_node(StudioKimyaGraph::get_node_types().find(is_image ? "image_plane" : "video_plane"));
	const Dictionary node = _node(selected_id);
	if (node.is_empty()) {
		return;
	}
	Dictionary params = node["params"];
	if (is_image) {
		// Pre-sized to the picture's own shape: its longest side is 4 m.
		params["texture_path"] = p_path;
		const Size2i pixels = StudioKimyaGraph::get_image_size(p_path);
		if (pixels.x > 0 && pixels.y > 0) {
			const double longest = MAX(pixels.x, pixels.y);
			params["width_m"] = 4.0 * pixels.x / longest;
			params["height_m"] = 4.0 * pixels.y / longest;
		}
	} else {
		params["video_path"] = p_path;
	}
	_graph_changed();
}

void StudioKimyaNodesPage::set_timeline_callbacks(const Callable &p_data, const Callable &p_video_audio) {
	timeline_data_callback = p_data;
	video_audio_callback = p_video_audio;
}

// The timeline's audio that overlaps this shot's clip, at the playhead: the clip it was opened from, else the
// first clip that uses this shot.
void StudioKimyaNodesPage::_play_audio() {
	if (!timeline_data_callback.is_valid()) {
		return;
	}
	const Dictionary timeline = timeline_data_callback.call();
	const Array clips = timeline.get("clips", Array());
	Dictionary used;
	for (int i = 0; i < clips.size(); i++) {
		const Dictionary clip = clips[i];
		if (String(clip.get("kind", String())) != "shot" || String(clip.get("path", String())) != shot_path) {
			continue;
		}
		if (String(clip.get("id", String())) == opened_clip) {
			used = clip;
			break;
		}
		if (used.is_empty() || double(clip.get("start_sec", 0.0)) < double(used.get("start_sec", 0.0))) {
			used = clip;
		}
	}
	if (used.is_empty() || play_clock < double(used.get("in_sec", 0.0)) || play_clock >= double(used.get("out_sec", 0.0))) {
		mixer->stop();
		return;
	}
	const double offset = double(used.get("start_sec", 0.0)) - double(used.get("in_sec", 0.0));
	double heard = 0.0;
	if (mixer->heard_time(heard)) {
		const double drift = heard - offset - play_clock;
		if (Math::abs(drift) > 0.08 && Math::abs(drift) < 0.5) {
			play_clock += drift; // The audio is what you sync to.
		}
	}
	mixer->sync(timeline, offset + play_clock);
}

void StudioKimyaNodesPage::_add_video_audio_pressed() {
	const Dictionary node = _node(selected_id);
	if (node.is_empty() || !video_audio_callback.is_valid()) {
		return;
	}
	const String video = Dictionary(node["params"]).get("video_path", String());
	if (video.is_empty()) {
		status_label->set_text(TTR("Choose a video first."));
		return;
	}
	video_audio_callback.call(video, shot_path, double(_base_value(node, "start_time_sec")), double(_base_value(node, "in_offset_sec")));
	status_label->set_text(TTR("Added the video's audio to the timeline. Save All (Ctrl+S) keeps it."));
}

String StudioKimyaNodesPage::_shot_prefix() const {
	return (installment_id.is_empty() ? String("shot") : installment_id + "_shot") + "_";
}

// The open shot may not be saved yet, so its number counts as used too.
int StudioKimyaNodesPage::_free_shot_number(const String &p_prefix) const {
	int n = 1;
	while (true) {
		const String path = StudioKimyaGraph::path_for_id(p_prefix + itos(n).pad_zeros(2));
		if (!FileAccess::exists(path) && path != shot_path) {
			return n;
		}
		n++;
	}
}

String StudioKimyaNodesPage::create_shot() {
	const String prefix = _shot_prefix();
	const int n = _free_shot_number(prefix);
	const String id = prefix + itos(n).pad_zeros(2);
	const String path = StudioKimyaGraph::path_for_id(id);
	const String error = StudioKimyaGraph::write_shot(path, StudioKimyaGraph::default_shot(id, vformat("Shot %s", itos(n).pad_zeros(2))));
	if (!error.is_empty()) {
		EditorNode::get_singleton()->show_warning(error);
		return String();
	}
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(path);
	}
	_refresh_shot_list();
	return path;
}

double StudioKimyaNodesPage::get_shot_duration(const String &p_path) {
	if (p_path == shot_path && !shot.is_empty()) {
		return shot["duration"];
	}
	String error;
	const Dictionary other = StudioKimyaGraph::read_shot(p_path, error);
	return other.is_empty() ? 0.0 : double(other.get("duration", 5.0));
}

// Resizing a shot's clip on the Timeline changes the shot. A shot with no other unsaved edits is saved at once.
void StudioKimyaNodesPage::set_shot_duration(const String &p_path, double p_seconds) {
	if (p_path == shot_path && !shot.is_empty()) {
		const bool was_dirty = dirty;
		shot["duration"] = p_seconds;
		duration_spin->set_value_no_signal(p_seconds);
		_set_dirty();
		_seek(MIN(time, p_seconds));
		if (!was_dirty) {
			String summary;
			_save_shot(summary);
		}
		return;
	}
	String error;
	Dictionary other = StudioKimyaGraph::read_shot(p_path, error);
	if (other.is_empty()) {
		return;
	}
	other["duration"] = p_seconds;
	error = StudioKimyaGraph::write_shot(p_path, other);
	if (!error.is_empty()) {
		EditorNode::get_singleton()->show_warning(error);
	} else if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(p_path);
	}
}

static StudioKimyaVideoPlane *_video_plane_of(const Node3D *p_holder) {
	return p_holder ? Object::cast_to<StudioKimyaVideoPlane>(p_holder->get_node_or_null(NodePath("Video"))) : nullptr;
}

void StudioKimyaNodesPage::_match_video_resolution() {
	const Dictionary node = _node(selected_id);
	const StudioKimyaVideoPlane *plane = _video_plane_of(_selected_holder());
	const Size2i pixels = plane ? plane->get_pixel_size() : Size2i();
	if (node.is_empty() || pixels.x <= 0 || pixels.y <= 0) {
		status_label->set_text(TTR("The video's size isn't known: choose a video and let it convert first."));
		return;
	}
	// The plane takes the video's shape already; only an uneven scale can stretch it.
	const Variant scale_value = _base_value(node, "scale");
	if (scale_value.get_type() == Variant::ARRAY) {
		const Array scale = scale_value;
		if (scale.size() >= 3 && !(Math::is_equal_approx(double(scale[0]), double(scale[1])) && Math::is_equal_approx(double(scale[0]), double(scale[2])))) {
			_write_value("param", "scale", _vec_array(Vector3(scale[0], scale[0], scale[0])));
		}
	}
	_write_value("param", "width_m", pixels.x / 1000.0);
	_queue_inspector();
	status_label->set_text(vformat(TTR("Matched %d x %d px."), pixels.x, pixels.y));
}

// Puts the shot's camera square in front of the video, as close as it needs to be for the video to fill the frame
// (a video of another shape than the output is cropped, never stretched).
void StudioKimyaNodesPage::_frame_camera_on_plane() {
	const Dictionary node = _node(selected_id);
	const bool image = String(node.get("type", String())) == "image_plane";
	const Node3D *holder = _selected_holder();
	const MeshInstance3D *plane = image ? (holder ? Object::cast_to<MeshInstance3D>(holder->get_node_or_null(NodePath("Image"))) : nullptr) : _video_plane_of(holder);
	if (node.is_empty() || !plane || !plane->is_inside_tree() || plane->get_mesh().is_null()) {
		status_label->set_text(image ? TTR("Select an ImagePlane that shows in the viewer (wired up to Render).") : TTR("Select a VideoPlane that shows in the viewer (wired up to Render)."));
		return;
	}
	const String camera_id = _view_camera_id();
	Transform3D camera_pose;
	real_t fov = 40.0;
	if (camera_id.is_empty() || !_camera_pose(camera_id, camera_pose, fov)) {
		status_label->set_text(TTR("Add a Camera node first."));
		return;
	}
	const Transform3D surface = plane->get_global_transform();
	const AABB bounds = plane->get_mesh()->get_aabb();
	const Vector3 size = bounds.size;
	const Vector3 center = surface.xform(bounds.get_center()); // A bottom-centre pivot puts the middle above the origin.
	const double width = size.x * surface.basis.get_column(0).length();
	const double height = size.y * surface.basis.get_column(1).length();
	const Vector3 front = surface.basis.get_column(2).normalized();
	const Vector3 up = surface.basis.get_column(1).normalized();
	if (width <= 0.0 || height <= 0.0 || front.is_zero_approx() || up.is_zero_approx()) {
		status_label->set_text(image ? TTR("The image plane has no size.") : TTR("The video plane has no size."));
		return;
	}
	const double half = Math::tan(Math::deg_to_rad(double(fov)) * 0.5);
	const double distance = MIN(height * 0.5 / half, width * 0.5 / (half * frame_aspect));
	const Transform3D wanted(Basis(up.cross(front), up, front).orthonormalized(), center + front * distance);
	Transform3D parent;
	if (live.nodes.has(camera_id) && !live.nodes[camera_id].is_empty()) {
		const Node3D *above = live.nodes[camera_id][0]->get_parent_node_3d();
		if (above && above->is_inside_tree()) {
			parent = above->get_global_transform();
		}
	}
	const Transform3D local = parent.affine_inverse() * wanted;
	const Vector3 euler = local.basis.orthonormalized().get_euler();

	const String plane_id = selected_id;
	selected_id = camera_id; // _write_value() edits the selected node, with the usual key rules.
	_write_value("param", "position", _vec_array(local.origin));
	_write_value("param", "rotation_deg", _vec_array(Vector3(Math::rad_to_deg(euler.x), Math::rad_to_deg(euler.y), Math::rad_to_deg(euler.z))));
	selected_id = plane_id;
	_refresh_key_buttons();
	_refresh_keys();
	_queue_inspector();
	overlays_dirty = true;
	const Array moves = Dictionary(_node(camera_id).get("params", Dictionary())).get("moves", Array());
	if (image) {
		status_label->set_text(moves.is_empty() ? String(TTR("Framed the image with the camera.")) : String(TTR("Framed the image, but the camera has camera moves, which may override it.")));
	} else {
		status_label->set_text(moves.is_empty() ? String(TTR("Framed the video with the camera.")) : String(TTR("Framed the video, but the camera has camera moves, which may override it.")));
	}
}

void StudioKimyaNodesPage::_viewport_context_menu(const Vector2 &p_position) {
	const String selected_type = _node(selected_id).get("type", String());
	if (selected_type != "video_plane" && selected_type != "image_plane") {
		return;
	}
	add_position = (graph->get_scroll_offset() + graph->get_size() * 0.5) / graph->get_zoom() / EDSCALE;
	_show_graph_menu(viewport->get_screen_position() + p_position);
}

bool StudioKimyaNodesPage::get_autosave(String &r_path, Dictionary &r_data) const {
	if (!dirty || shot.is_empty()) {
		return false;
	}
	r_path = shot_path;
	r_data = shot;
	return true;
}

void StudioKimyaNodesPage::reload_from_disk(const String &p_path) {
	if (p_path == shot_path) {
		dirty = false;
		_load_shot(p_path);
	} else {
		_refresh_shot_list();
	}
}

void StudioKimyaNodesPage::refresh_output() {
	if (is_visible_in_tree()) {
		_refresh_project();
	}
}

bool StudioKimyaNodesPage::drop_files(const PackedStringArray &p_files, const Point2 &p_global) {
	if (!is_visible_in_tree() || !get_global_rect().has_point(p_global)) {
		return false;
	}
	if (shot.is_empty()) {
		status_label->set_text(TTR("Make or open a shot first (+ New Shot), then drop files on it."));
		return true;
	}
	const bool on_graph = graph->is_visible_in_tree() && graph->get_global_rect().has_point(p_global);
	Vector2 place = on_graph ? (p_global - graph->get_global_position() + graph->get_scroll_offset()) / graph->get_zoom() / EDSCALE : (graph->get_scroll_offset() + graph->get_size() * 0.5) / graph->get_zoom() / EDSCALE;
	const PackedStringArray types = StudioKimyaGraph::get_node_types();
	PackedStringArray skipped;
	for (const String &file : p_files) {
		const String extension = file.get_extension().to_lower();
		const bool is_video = StudioKimyaSequence::kind_of_file(file) == "video";
		const bool is_image = StudioKimyaProject::is_image_file(file); // png, jpg, jpeg, webp: an ImagePlane.
		const bool is_asset = extension == "glb";
		if (!is_video && !is_asset && !is_image) {
			skipped.push_back(file.get_file());
			continue;
		}
		String error;
		const String path = StudioKimyaProject::import_media(file, error, is_image ? String() : String("media"));
		if (path.is_empty()) {
			status_label->set_text(error);
			continue;
		}
		add_position = place;
		_add_node(types.find(is_video ? "video_plane" : (is_image ? "image_plane" : "asset")));
		const Dictionary node = _node(selected_id);
		if (node.is_empty()) {
			continue;
		}
		Dictionary params = node["params"];
		if (is_image) {
			// Pre-sized to the picture's own shape: its longest side is 4 m.
			params["texture_path"] = path;
			const Size2i pixels = StudioKimyaGraph::get_image_size(path);
			if (pixels.x > 0 && pixels.y > 0) {
				const double longest = MAX(pixels.x, pixels.y);
				params["width_m"] = 4.0 * pixels.x / longest;
				params["height_m"] = 4.0 * pixels.y / longest;
			}
		} else {
			params[is_video ? "video_path" : "source"] = path;
		}
		place += Vector2(40, 40);
	}
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->scan_changes();
	}
	_graph_changed();
	if (!skipped.is_empty()) {
		status_label->set_text(vformat(TTR("Nodes takes videos, images and .glb models. Skipped: %s"), String(", ").join(skipped)));
	}
	return true;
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
	if (select_mode || fullscreen) {
		return state;
	}
	const Dictionary node = _node(selected_id);
	const String type = node.get("type", String());
	Node3D *holder = _selected_holder();
	// No handles on the camera being looked through: they would sit on the eye.
	if (type == "camera" && camera_view_button->is_pressed() && selected_id == _view_camera_id()) {
		return state;
	}
	if (type == "camera" && !holder) { // Not wired to Render: placed from its parameters.
		Transform3D pose;
		real_t fov = 40.0;
		if (_camera_pose(selected_id, pose, fov)) {
			const Vector3 euler = pose.basis.get_euler();
			state.valid = true;
			state.position = pose.origin;
			state.rotation_deg = Vector3(Math::rad_to_deg(euler.x), Math::rad_to_deg(euler.y), Math::rad_to_deg(euler.z));
		}
		return state;
	}
	if (node.is_empty() || type == "merge" || type == "render" || StudioKimyaGraph::is_overlay_type(type) || StudioKimyaGraph::is_hidden(node) || !holder || !holder->is_inside_tree()) {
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
	if (!holder) {
		const StudioGizmo3D::State old = gizmo_get_state();
		if (old.valid && String(_node(selected_id).get("type", String())) == "camera") {
			if (!p_state.position.is_equal_approx(old.position)) {
				_write_value("param", "position", _vec_array(p_state.position));
			}
			if (!p_state.rotation_deg.is_equal_approx(old.rotation_deg)) {
				_write_value("param", "rotation_deg", _vec_array(p_state.rotation_deg));
			}
			_queue_inspector();
		}
		return;
	}
	if (!holder->is_inside_tree()) {
		return;
	}
	const Node3D *parent = holder->get_parent_node_3d();
	const Vector3 local = parent ? parent->get_global_transform().affine_inverse().xform(p_state.position) : p_state.position;
	const Vector3 old_position = holder->get_position();
	const Vector3 old_rotation = holder->get_rotation_degrees();
	const Vector3 old_scale = holder->get_scale();
	// The gizmo sits on the primary object; the rest of a multi-selection gets the same change (moved by the same
	// world offset, turned by the same Euler step in place, scaled by the same ratio).
	const Vector3 delta_position = p_state.position - holder->get_global_transform().origin;
	const Vector3 delta_rotation = p_state.rotation_deg - old_rotation;
	Vector3 ratio(1, 1, 1);
	if (p_state.scalable) {
		for (int c = 0; c < 3; c++) {
			ratio[c] = Math::abs(old_scale[c]) > 0.0001 ? p_state.size[c] / old_scale[c] : 1.0;
		}
	}
	const Vector<String> others = _selected_ids();
	if (!local.is_equal_approx(old_position)) {
		_write_value("param", "position", _vec_array(local));
	}
	if (!p_state.rotation_deg.is_equal_approx(old_rotation)) {
		_write_value("param", "rotation_deg", _vec_array(p_state.rotation_deg));
	}
	if (p_state.scalable && !p_state.size.is_equal_approx(old_scale)) {
		_write_value("param", "scale", _vec_array(p_state.size));
	}
	if (others.size() > 1) {
		const String primary = selected_id;
		for (const String &id : others) {
			const Dictionary other = _node(id);
			const String other_type = other.get("type", String());
			if (id == primary || other.is_empty() || other_type == "merge" || other_type == "render" || StudioKimyaGraph::is_overlay_type(other_type) || StudioKimyaGraph::is_hidden(other) || !live.nodes.has(id) || live.nodes[id].is_empty()) {
				continue;
			}
			Node3D *other_holder = live.nodes[id][0];
			if (!other_holder->is_inside_tree()) {
				continue;
			}
			const Dictionary other_params = other.get("params", Dictionary());
			selected_id = id; // _write_value() edits the selected node, with the usual key rules.
			if (!delta_position.is_zero_approx() && other_params.has("position")) {
				const Node3D *other_parent = other_holder->get_parent_node_3d();
				const Vector3 world = other_holder->get_global_transform().origin + delta_position;
				_write_value("param", "position", _vec_array(other_parent ? other_parent->get_global_transform().affine_inverse().xform(world) : world));
			}
			if (!delta_rotation.is_zero_approx() && other_params.has("rotation_deg")) {
				_write_value("param", "rotation_deg", _vec_array(other_holder->get_rotation_degrees() + delta_rotation));
			}
			if (p_state.scalable && !ratio.is_equal_approx(Vector3(1, 1, 1)) && other_params.has("scale")) {
				_write_value("param", "scale", _vec_array(other_holder->get_scale() * ratio));
			}
		}
		selected_id = primary;
		_refresh_key_buttons();
	}
	_queue_inspector();
}

void StudioKimyaNodesPage::_viewport_input(const Ref<InputEvent> &p_event) {
	if (fullscreen) {
		return;
	}
	if (hud_snap->is_pressed()) {
		gizmo.set_snaps(0.25, 15.0);
	} else {
		gizmo.set_snaps(0.05, 5.0);
	}
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid() && button->get_button_index() == MouseButton::LEFT) {
		if (button->is_pressed()) {
			viewport->grab_focus();
		}
		if (gizmo.handle_button(button)) {
			pick_pending = false;
			viewport->accept_event();
		} else if (button->is_pressed()) {
			pick_pending = true;
			marquee_active = false;
			pick_press = button->get_position();
		} else if (pick_pending) {
			pick_pending = false;
			if (marquee_active) {
				// A drag: select what the box covers (Shift adds to the selection).
				marquee_active = false;
				marquee->clear();
				_marquee_select(Rect2(pick_press, button->get_position() - pick_press).abs(), button->is_shift_pressed());
				viewport->accept_event();
			} else if (pick_press.distance_to(button->get_position()) < 4 * EDSCALE) {
				// A click, not a drag. Shift+click toggles the object in the selection.
				const String id = _pick_node(button->get_position());
				if (!id.is_empty()) {
					if (button->is_shift_pressed()) {
						_toggle_selected(id);
					} else {
						_select_only(id);
					}
				}
			}
		}
		return;
	}
	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid() && pick_pending) {
		if (!(int(motion->get_button_mask()) & int(MouseButtonMask::LEFT))) {
			pick_pending = false; // The release went elsewhere.
			marquee_active = false;
			marquee->clear();
		} else if (marquee_active || pick_press.distance_to(motion->get_position()) >= 4 * EDSCALE) {
			marquee_active = true;
			marquee->set_box(Rect2(pick_press, motion->get_position() - pick_press).abs());
			viewport->accept_event();
			return;
		}
	}
	if (motion.is_valid() && gizmo.handle_motion(motion)) {
		viewport->accept_event();
	}
}

// What the marquee covers: objects whose bounds' centre falls inside the box on screen (a camera or light by its body).
// The selection is the graph's own, so duplicate, copy, delete and the gizmo act on all of it.
void StudioKimyaNodesPage::_marquee_select(const Rect2 &p_box, bool p_add) {
	HashSet<const Node *> holders;
	for (const KeyValue<String, Vector<Node3D *>> &E : live.nodes) {
		for (const Node3D *holder : E.value) {
			holders.insert(holder);
		}
	}
	Vector<String> hit;
	const Array nodes = shot.get("nodes", Array());
	for (int i = 0; i < nodes.size(); i++) {
		const Dictionary node = nodes[i];
		const String id = node["id"];
		const String type = node["type"];
		if (type == "merge" || type == "render" || StudioKimyaGraph::is_overlay_type(type) || StudioKimyaGraph::is_hidden(node)) {
			continue;
		}
		Vector3 world;
		bool found = false;
		if (type == "camera") {
			Transform3D pose;
			real_t fov = 40.0;
			if (!camera_view_button->is_pressed() && _camera_pose(id, pose, fov)) {
				world = pose.origin;
				found = true;
			}
		} else if (live.nodes.has(id)) {
			for (Node3D *holder : live.nodes[id]) {
				if (!holder->is_inside_tree()) {
					continue;
				}
				AABB box;
				bool any = false;
				_merge_bounds(holder, holder->get_global_transform().affine_inverse(), holders, box, any);
				world = holder->get_global_transform().xform(any ? box.get_center() : Vector3());
				found = true;
				break;
			}
		}
		if (!found) {
			continue;
		}
		bool behind = false;
		const Point2 at = viewport->project_point(world, behind);
		if (!behind && p_box.has_point(at)) {
			hit.push_back(id);
		}
	}
	const Vector<String> keep = p_add ? _selected_ids() : Vector<String>();
	syncing_selection = true;
	for (int i = 0; i < graph->get_child_count(); i++) {
		if (GraphNode *graph_node = Object::cast_to<GraphNode>(graph->get_child(i))) {
			const String name = graph_node->get_name();
			graph_node->set_selected(keep.has(name) || hit.has(name));
		}
	}
	syncing_selection = false;
	overlays_dirty = true;
	if (!hit.is_empty()) {
		_select(hit[hit.size() - 1]);
	} else if (!p_add) {
		_select(String());
	}
	_sync_outliner();
	_queue_inspector();
	gizmo.update();
	status_label->set_text(hit.is_empty() ? String() : vformat(TTR("Selected %d object(s)."), _selected_ids().size()));
}

void StudioKimyaNodesPage::_toggle_selected(const String &p_id) {
	GraphNode *card = Object::cast_to<GraphNode>(graph->get_node_or_null(NodePath(p_id)));
	if (!card) {
		return;
	}
	syncing_selection = true;
	card->set_selected(!card->is_selected());
	syncing_selection = false;
	overlays_dirty = true;
	if (card->is_selected()) {
		_select(p_id);
	} else if (selected_id == p_id) {
		const Vector<String> rest = _selected_ids();
		_select(rest.is_empty() ? String() : rest[rest.size() - 1]);
	}
	_sync_outliner();
	_queue_inspector();
	gizmo.update();
}

void StudioKimyaNodesPage::_mode_pressed(int p_mode) {
	static const StudioGizmo3D::Mode modes[] = { StudioGizmo3D::MODE_MOVE, StudioGizmo3D::MODE_ROTATE, StudioGizmo3D::MODE_SCALE };
	select_mode = p_mode == 0;
	if (!select_mode) {
		gizmo.set_mode(modes[p_mode - 1]);
	}
	tool_mode = p_mode;
	gizmo.update();
}

void StudioKimyaNodesPage::_import_pressed() {
	if (import_callback.is_valid()) {
		import_callback.call();
	}
}

void StudioKimyaNodesPage::_viewport_resized() {
	_apply_time();
}

String StudioKimyaNodesPage::_pick_node(const Point2 &p_position) const {
	const Vector3 origin = viewport->get_ray_origin(p_position);
	const Vector3 direction = viewport->get_ray_direction(p_position);
	HashSet<const Node *> holders;
	for (const KeyValue<String, Vector<Node3D *>> &E : live.nodes) {
		for (const Node3D *holder : E.value) {
			holders.insert(holder);
		}
	}
	String picked;
	real_t nearest = 1e20;
	const auto test = [&](const String &p_id, const Transform3D &p_transform, const AABB &p_box) {
		real_t distance = 0;
		if (_ray_box(origin, direction, p_transform, p_box, distance) && distance < nearest) {
			nearest = distance;
			picked = p_id;
		}
	};
	const Array nodes = shot.get("nodes", Array());
	for (int i = 0; i < nodes.size(); i++) {
		const Dictionary node = nodes[i];
		const String id = node["id"];
		const String type = node["type"];
		if (StudioKimyaGraph::is_hidden(node)) {
			continue; // Hidden objects can't be clicked.
		}
		if (type == "camera") {
			Transform3D pose;
			real_t fov = 40.0;
			if (!camera_view_button->is_pressed() && _camera_pose(id, pose, fov)) {
				test(id, pose, AABB(Vector3(-0.15, -0.12, 0.05), Vector3(0.3, 0.24, 0.35))); // Its drawn body.
			}
			continue;
		}
		if (!live.nodes.has(id)) {
			continue;
		}
		for (Node3D *holder : live.nodes[id]) {
			if (!holder->is_inside_tree()) {
				continue;
			}
			if (type == "light") {
				test(id, holder->get_global_transform(), AABB(Vector3(-0.25, -0.25, -0.25), Vector3(0.5, 0.5, 0.5)));
				continue;
			}
			AABB box;
			bool any = false;
			_merge_bounds(holder, holder->get_global_transform().affine_inverse(), holders, box, any);
			if (!any) {
				continue;
			}
			if ((type == "video_plane" && String(Dictionary(node["params"]).get("billboard", "disabled")) != "disabled") || (type == "image_plane" && String(Dictionary(node["params"]).get("billboard_mode", "disabled")) != "disabled")) {
				// The quad turns in the shader; a cube of its longest side covers every facing.
				const real_t side = box.get_longest_axis_size();
				box = AABB(box.get_center() - Vector3(side, side, side) * 0.5, Vector3(side, side, side));
			}
			test(id, holder->get_global_transform(), box);
		}
	}
	return picked;
}

void StudioKimyaNodesPage::_frame_selected() {
	const String type = _node(selected_id).get("type", String());
	AABB bounds;
	bool any = false;
	if (type == "camera") {
		Transform3D pose;
		real_t fov = 40.0;
		if (_camera_pose(selected_id, pose, fov)) {
			bounds = AABB(pose.origin - Vector3(0.5, 0.5, 0.5), Vector3(1, 1, 1));
			any = true;
		}
	} else if (live.nodes.has(selected_id)) {
		for (Node3D *holder : live.nodes[selected_id]) {
			if (!holder->is_inside_tree()) {
				continue;
			}
			AABB box;
			bool found = false;
			_merge_bounds(holder, Transform3D(), HashSet<const Node *>(), box, found);
			if (!found) {
				box = AABB(holder->get_global_transform().origin - Vector3(0.5, 0.5, 0.5), Vector3(1, 1, 1));
			}
			bounds = any ? bounds.merge(box) : box;
			any = true;
		}
	}
	if (!any) {
		return;
	}
	if (camera_view_button->is_pressed()) {
		camera_view_button->set_pressed(false); // Framing moves the free camera.
	}
	viewport->frame_aabb(bounds);
}

void StudioKimyaNodesPage::_frame_graph() {
	Rect2 bounds;
	bool any = false;
	for (int i = 0; i < graph->get_child_count(); i++) {
		GraphNode *graph_node = Object::cast_to<GraphNode>(graph->get_child(i));
		if (!graph_node) {
			continue;
		}
		const Rect2 box(graph_node->get_position_offset(), graph_node->get_size().max(graph_node->get_combined_minimum_size()));
		bounds = any ? bounds.merge(box) : box;
		any = true;
	}
	if (!any) {
		return;
	}
	bounds = bounds.grow(40 * EDSCALE);
	const Size2 view = graph->get_size();
	const real_t zoom = CLAMP(MIN(view.x / bounds.size.x, view.y / bounds.size.y), real_t(0.4), real_t(1.0));
	graph->set_zoom(zoom);
	graph->set_scroll_offset(bounds.get_center() * zoom - view * 0.5);
}

void StudioKimyaNodesPage::_notification(int p_what) {
	if (p_what == NOTIFICATION_VISIBILITY_CHANGED && !is_visible_in_tree()) {
		if (mixer) {
			mixer->stop();
		}
		if (fullscreen) {
			callable_mp(this, &StudioKimyaNodesPage::_set_fullscreen).call_deferred(false); // Not while the tree is busy.
		}
	} else if (p_what == NOTIFICATION_VISIBILITY_CHANGED) {
		mixer->forget(); // The audio files may have changed.
		_refresh_project();
		_refresh_shot_list();
	} else if (p_what == NOTIFICATION_PROCESS && is_visible_in_tree()) {
		if (playing && !shot.is_empty()) {
			const double duration = MAX(double(shot["duration"]), 0.01);
			play_clock += get_process_delta_time();
			if (play_clock >= duration) {
				play_clock = Math::fmod(play_clock, duration); // Loops.
			}
			_play_audio();
			// The shown time is always a whole frame; each frame is evaluated on its own.
			const double frame_time = Math::floor(play_clock * fps + 1e-6) / fps;
			if (!Math::is_equal_approx(frame_time, time)) {
				time = frame_time;
				_apply_time();
				_update_time_ui();
			}
		}
		const int generation = StudioKimyaVideo::poll();
		if (generation != video_generation) {
			video_generation = generation;
			_rebuild_scene(); // A converted video can be shown now.
			_queue_inspector();
		}
		_update_video_progress();
		if (graph_frame_delay > 0 && graph->is_visible_in_tree() && graph->get_size().y > 1 && --graph_frame_delay == 0) {
			_frame_graph();
		}
		if (inspector_waiting && !StudioDragNumber::is_dragging_any()) {
			inspector_waiting = false;
			_queue_inspector();
		}
		if (history_pending && !Input::get_singleton()->is_mouse_button_pressed(MouseButton::LEFT)) {
			_commit_history(); // A whole drag is one undo step.
		}
		if (overlays_dirty) {
			_update_overlays();
		}
		_sync_hud();
		gizmo.update(); // Keeps the handles a constant size on screen as the camera moves.
	}
}

// ---------------------------------------------------------------------------------------------

StudioKimyaNodesPage::StudioKimyaNodesPage() {
	set_v_size_flags(SIZE_EXPAND_FILL);

	// Shot toolbar.
	HFlowContainer *shot_bar = memnew(HFlowContainer);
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
	Label *duration_label = memnew(Label);
	duration_label->set_text(TTR("Duration (s):"));
	shot_bar->add_child(duration_label);
	duration_spin = memnew(StudioDragNumber);
	duration_spin->set_min(0.1);
	duration_spin->set_max(3600);
	duration_spin->set_step(0.01);
	duration_spin->set_default_value(5.0);
	duration_spin->set_value_no_signal(5.0);
	duration_spin->connect(SceneStringName(value_changed), callable_mp(this, &StudioKimyaNodesPage::_duration_changed));
	shot_bar->add_child(duration_spin);
	shot_bar->add_child(memnew(VSeparator));
	add_node_button = memnew(MenuButton);
	add_node_button->set_text(TTR("+ Add Node"));
	add_node_button->set_flat(false);
	graph_menu = memnew(PopupMenu);
	graph_add_menu = memnew(PopupMenu);
	const PackedStringArray types = StudioKimyaGraph::get_node_types();
	const PackedStringArray MEDIA_MENU_TYPES({ "video_plane", "image_plane" });
	const PackedStringArray OVERLAY_MENU_TYPES({ "dialogue_box", "balloon", "subtitle", "image_overlay" });
	for (PopupMenu *menu : { add_node_button->get_popup(), graph_add_menu }) {
		for (int i = 0; i < types.size(); i++) {
			if (MEDIA_MENU_TYPES.has(types[i]) || OVERLAY_MENU_TYPES.has(types[i])) {
				continue; // In the Media and Overlays submenus below.
			}
			if (types[i] != "light") {
				menu->add_item(StudioKimyaGraph::get_type_label(types[i]), i);
				continue;
			}
			// One entry per kind of light; each makes a "light" node, so old shots stay as they were.
			PopupMenu *lights = memnew(PopupMenu);
			for (int kind = 0; kind < LIGHT_KINDS; kind++) {
				lights->add_item(TTRGET(LIGHT_LABELS[kind]), LIGHT_MENU_BASE + kind);
			}
			lights->connect("id_pressed", callable_mp(this, &StudioKimyaNodesPage::_add_node));
			menu->add_submenu_node_item(TTR("Lights"), lights);
		}
		// Media (Video Plane, Image Plane) and Overlays (Dialogue Box, Balloon, Subtitle, Image Overlay): menu IDs stay type indices.
		for (int group = 0; group < 2; group++) {
			PopupMenu *submenu = memnew(PopupMenu);
			for (const String &group_type : (group == 0 ? MEDIA_MENU_TYPES : OVERLAY_MENU_TYPES)) {
				const int index = types.find(group_type);
				if (index >= 0) {
					submenu->add_item(StudioKimyaGraph::get_type_label(group_type), index);
				}
			}
			submenu->connect("id_pressed", callable_mp(this, &StudioKimyaNodesPage::_add_node));
			menu->add_submenu_node_item(group == 0 ? TTR("Media") : TTR("Overlays"), submenu);
		}
	}
	add_node_button->get_popup()->connect("about_to_popup", callable_mp(this, &StudioKimyaNodesPage::_add_menu_about_to_popup));
	add_node_button->get_popup()->connect("id_pressed", callable_mp(this, &StudioKimyaNodesPage::_add_node));
	graph_add_menu->connect("id_pressed", callable_mp(this, &StudioKimyaNodesPage::_add_node));
	graph_menu->add_submenu_node_item(TTR("Add Node"), graph_add_menu);
	graph_menu->add_separator();
	graph_menu->add_item(TTR("Rename..."), GRAPH_MENU_RENAME);
	graph_menu->add_item(TTR("Duplicate (Ctrl+D)"), GRAPH_MENU_DUPLICATE);
	graph_menu->add_item(TTR("Cut (Ctrl+X)"), GRAPH_MENU_CUT);
	graph_menu->add_item(TTR("Copy (Ctrl+C)"), GRAPH_MENU_COPY);
	graph_menu->add_item(TTR("Paste (Ctrl+V)"), GRAPH_MENU_PASTE);
	graph_menu->add_separator();
	graph_menu->add_item(TTR("Disconnect Wires"), GRAPH_MENU_DISCONNECT);
	graph_menu->add_item(TTR("Delete (Del / Backspace)"), GRAPH_MENU_DELETE);
	graph_menu->add_separator();
	graph_menu->add_item(TTR("Frame Camera in Front of Video"), GRAPH_MENU_FRAME_VIDEO);
	graph_menu->add_item(TTR("Frame Camera in Front of Image"), GRAPH_MENU_FRAME_IMAGE);
	graph_menu->connect("id_pressed", callable_mp(this, &StudioKimyaNodesPage::_graph_menu_pressed));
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
	video_dialog = memnew(EditorFileDialog);
	video_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_FILE);
	video_dialog->set_access(FileDialog::ACCESS_FILESYSTEM);
	video_dialog->add_filter("*.ogv, *.mp4, *.mov, *.webm", TTR("Video"));
	video_dialog->set_title(TTR("Choose a Video"));
	video_dialog->connect("file_selected", callable_mp(this, &StudioKimyaNodesPage::_video_chosen));
	add_child(video_dialog);
	rename_dialog = memnew(ConfirmationDialog);
	rename_dialog->set_title(TTR("Rename"));
	rename_edit = memnew(LineEdit);
	rename_dialog->add_child(rename_edit);
	rename_dialog->register_text_enter(rename_edit);
	rename_dialog->connect("confirmed", callable_mp(this, &StudioKimyaNodesPage::_rename_confirmed));
	add_child(rename_dialog);
	image_dialog = memnew(EditorFileDialog);
	image_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_FILE);
	image_dialog->set_access(FileDialog::ACCESS_FILESYSTEM);
	image_dialog->add_filter("*.png, *.jpg, *.jpeg, *.webp", TTR("Image"));
	image_dialog->set_title(TTR("Choose an Image"));
	image_dialog->connect("file_selected", callable_mp(this, &StudioKimyaNodesPage::_image_chosen));
	add_child(image_dialog);
	video_trim = memnew(StudioKimyaVideoTrimDialog);
	video_trim->set_edit_callback(callable_mp(this, &StudioKimyaNodesPage::_video_edited));
	add_child(video_trim);
	shot_bar->add_child(add_node_button);
	Button *import_button = memnew(Button);
	import_button->set_text(TTR("Import..."));
	import_button->set_tooltip_text(TTR("Import from Project: characters, props and sets from another Shika or Kimya project."));
	import_button->connect(SceneStringName(pressed), callable_mp(this, &StudioKimyaNodesPage::_import_pressed));
	shot_bar->add_child(import_button);
	auto_key_button = memnew(Button);
	auto_key_button->set_text(TTR("Auto Key"));
	auto_key_button->set_toggle_mode(true);
	auto_key_button->set_tooltip_text(TTR("On: every edit (inspector or gizmo) keys the value at the current time. Off: values that already have keys are still keyed; the rest change their static value."));
	shot_bar->add_child(auto_key_button);
	status_label = memnew(Label);
	status_label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	status_label->set_mouse_filter(MOUSE_FILTER_PASS);
	status_label->add_theme_color_override(SceneStringName(font_color), Color(1.0, 0.8, 0.45));
	add_child(status_label);

	// Workspace: free sub-windows. Their default places are set below, as fractions of the canvas.
	dock = memnew(StudioKimyaDock);
	dock->setup("nodes", callable_mp(this, &StudioKimyaNodesPage::_layout_changed));
	add_child(dock);
	fullscreen_host = memnew(VBoxContainer);
	fullscreen_host->set_v_size_flags(SIZE_EXPAND_FILL);
	fullscreen_host->hide();
	add_child(fullscreen_host);

	// The live viewer.
	VBoxContainer *viewer_column = memnew(VBoxContainer);
	camera_view_button = memnew(Button);
	camera_view_button->set_toggle_mode(true);
	camera_view_button->set_tooltip_text(TTR("Camera View looks through the shot's render camera (the first Camera upstream of Render). Free Roam is a free orbit / fly view that shows the cameras. Tab switches."));
	camera_view_button->connect(SceneStringName(toggled), callable_mp(this, &StudioKimyaNodesPage::_camera_view_toggled));
	add_child(camera_view_button); // Never shown: it holds the view's state for Tab and the margin's Cam button.
	camera_view_button->hide();
	viewer_column->add_theme_constant_override("separation", 0);
	mixer = memnew(StudioKimyaMixer);
	add_child(mixer);
	viewport = memnew(StudioPropViewport);
	viewport->set_h_size_flags(SIZE_EXPAND_FILL);
	viewport->set_v_size_flags(SIZE_EXPAND_FILL);
	viewport->set_clip_contents(true);
	viewport->set_tooltip_text(TTR("Click an object to select it; G frames it, F shows the preview fullscreen. Drag the gizmo handles to move, rotate or scale it. Middle-drag orbits, the wheel zooms; hold the right button to fly (W A S D, Q / E). Tab: Camera View / Free Roam."));
	viewport->connect(SceneStringName(gui_input), callable_mp(this, &StudioKimyaNodesPage::_viewport_input));
	viewer_column->add_child(viewport);
	gizmo.setup(viewport, this);
	viewport->set_context_menu_callback(callable_mp(this, &StudioKimyaNodesPage::_viewport_context_menu));
	frame_guide = memnew(StudioKimyaFrameGuide);
	frame_guide->set_mouse_filter(MOUSE_FILTER_IGNORE);
	viewport->add_child(frame_guide);
	frame_guide->set_anchors_and_offsets_preset(PRESET_FULL_RECT);
	marquee = memnew(StudioKimyaMarquee);
	marquee->set_mouse_filter(MOUSE_FILTER_IGNORE);
	viewport->add_child(marquee);
	marquee->set_anchors_and_offsets_preset(PRESET_FULL_RECT);
	viewport->connect("resized", callable_mp(this, &StudioKimyaNodesPage::_viewport_resized), CONNECT_DEFERRED);

	Ref<ImmediateMesh> overlay_mesh;
	overlay_mesh.instantiate();
	Ref<StandardMaterial3D> overlay_material;
	overlay_material.instantiate();
	overlay_material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	overlay_material->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	overlay_material->set_flag(BaseMaterial3D::FLAG_DISABLE_DEPTH_TEST, true);
	overlay_lines = memnew(MeshInstance3D);
	overlay_lines->set_mesh(overlay_mesh);
	overlay_lines->set_material_override(overlay_material);
	overlay_lines->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	viewport->get_overlay_root()->add_child(overlay_lines);

	// The stage outliner and the inspector.
	outliner = memnew(ItemList);
	outliner->set_v_size_flags(SIZE_EXPAND_FILL);
	outliner->set_custom_minimum_size(Size2(0, 40) * EDSCALE);
	outliner->set_allow_rmb_select(true);
	outliner->set_select_mode(ItemList::SELECT_MULTI);
	outliner->set_tooltip_text(TTR("Stage Outliner: the shot's objects. Click to select (Ctrl or Shift for several), right-click for node actions."));
	outliner->connect("multi_selected", callable_mp(this, &StudioKimyaNodesPage::_outliner_multi_selected));
	outliner->connect("item_clicked", callable_mp(this, &StudioKimyaNodesPage::_outliner_clicked));
	outliner->connect("item_activated", callable_mp(this, &StudioKimyaNodesPage::_outliner_activated)); // Double-click: rename.
	ScrollContainer *inspector_scroll = memnew(ScrollContainer);
	inspector_scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_AUTO);
	inspector_scroll->set_v_size_flags(SIZE_EXPAND_FILL);
	inspector = memnew(VBoxContainer);
	inspector->set_h_size_flags(SIZE_EXPAND_FILL);
	inspector_scroll->add_child(inspector);

	// The dope sheet and curve editor, one panel.
	keyframes = memnew(StudioKimyaKeyframes);
	StudioKimyaKeyframes::Actions actions;
	actions.seek = callable_mp(this, &StudioKimyaNodesPage::_seek);
	actions.select_node = callable_mp(this, &StudioKimyaNodesPage::_select_only);
	actions.changed = callable_mp(this, &StudioKimyaNodesPage::_keys_changed);
	actions.status = callable_mp(this, &StudioKimyaNodesPage::_set_status);
	actions.play = callable_mp(this, &StudioKimyaNodesPage::_play_pressed);
	actions.stop = callable_mp(this, &StudioKimyaNodesPage::_stop_pressed);
	actions.key = callable_mp(this, &StudioKimyaNodesPage::_hud_key);
	actions.step = callable_mp(this, &StudioKimyaNodesPage::_hud_step_key);
	actions.auto_key = callable_mp(this, &StudioKimyaNodesPage::_hud_auto_key_pressed);
	actions.graph = callable_mp(this, &StudioKimyaNodesPage::_graph_toggle_pressed);
	keyframes->set_actions(actions);

	graph = memnew(GraphEdit);
	graph->set_v_size_flags(SIZE_EXPAND_FILL);
	graph->set_custom_minimum_size(Size2(0, 40) * EDSCALE);
	graph->set_right_disconnects(true);
	graph->connect("connection_request", callable_mp(this, &StudioKimyaNodesPage::_connection_request), CONNECT_DEFERRED);
	graph->connect("disconnection_request", callable_mp(this, &StudioKimyaNodesPage::_disconnection_request), CONNECT_DEFERRED);
	graph->connect("node_selected", callable_mp(this, &StudioKimyaNodesPage::_node_selected));
	graph->connect("node_deselected", callable_mp(this, &StudioKimyaNodesPage::_node_deselected));
	graph->connect("delete_nodes_request", callable_mp(this, &StudioKimyaNodesPage::_delete_nodes_request), CONNECT_DEFERRED);
	graph->connect("popup_request", callable_mp(this, &StudioKimyaNodesPage::_graph_popup_request));

	// Later panels sit above earlier ones.
	dock->add_panel("viewport", TTR("Viewer"), viewer_column, Rect2(0, 0, 0.72, 0.54));
	dock->set_panel_flush("viewport"); // The picture runs to the window's edges.
	dock->add_panel("graph", TTR("Node Graph"), graph, Rect2(0, 0.54, 0.28, 0.46));
	dock->add_panel("keyframes", TTR("Keyframes"), keyframes, Rect2(0.28, 0.54, 0.44, 0.46));
	dock->add_panel("outliner", TTR("Stage Outliner"), outliner, Rect2(0.72, 0, 0.28, 0.28));
	dock->add_panel("inspector", TTR("Node Inspector"), inspector_scroll, Rect2(0.72, 0.28, 0.28, 0.72));
	dock->load();
	graph_visible = !dock->is_panel_hidden("graph");
	_build_hud();

	_update_graph_panel();
	_update_time_ui();
	_queue_inspector();
	set_process(true);
	set_process_input(true);

#ifdef DEBUG_ENABLED
	const String failures = StudioKimyaGraph::self_test();
	if (!failures.is_empty()) {
		ERR_PRINT("Kimya graph self-test failed: " + failures);
	}
#endif
}
