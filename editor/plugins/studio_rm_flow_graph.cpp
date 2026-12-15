/**************************************************************************/
/*  studio_rm_flow_graph.cpp                                            */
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


// rm-studio branch only (Reality's Mirage). Never port this file to main, which stays game-agnostic.

#include "studio_rm_flow_graph.h"

#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "editor/plugins/studio_editor_plugin.h" // StudioDoors, StudioAreas.
#include "editor/plugins/studio_rm_events.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/graph_node.h"
#include "scene/gui/label.h"
#include "scene/gui/popup_menu.h"

static const char *LAYOUT_PATH = "res://data/rm_flow_layout.json";
static const char *EXPEDITIONS_PATH = "res://data/rm_expeditions.json";
static const char *EVENTS_DIR = "res://events";

static const Color PORT_EXIT = Color(0.45, 0.85, 0.8);
static const Color PORT_EVENT = Color(1.0, 0.7, 0.35);
static const Color PORT_FLOW = Color(0.55, 0.8, 1.0);

static Dictionary _read_json_file(const String &p_path) {
	if (!FileAccess::exists(p_path)) {
		return Dictionary();
	}
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(FileAccess::get_file_as_string(p_path)) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		return Dictionary();
	}
	return json->get_data();
}

// res://data/rm_flow_layout.json: {"version": 1, "topology": {key: [x, y]}, "events": {event id: {node: [x, y]}}}.
// Written (tab indent, trailing newline) only when the text changed.
static void _store_layout(const String &p_section, const String &p_group, const String &p_node, const Vector2 &p_position) {
	Dictionary root = _read_json_file(LAYOUT_PATH);
	const String old_text = FileAccess::exists(LAYOUT_PATH) ? FileAccess::get_file_as_string(LAYOUT_PATH) : String();
	Dictionary section = root.get(p_section, Dictionary());
	Array point;
	point.push_back(int(Math::round(p_position.x)));
	point.push_back(int(Math::round(p_position.y)));
	if (p_group.is_empty()) {
		section[p_node] = point;
	} else {
		Dictionary group = section.get(p_group, Dictionary());
		group[p_node] = point;
		section[p_group] = group;
	}
	root["version"] = 1;
	root[p_section] = section;
	const String text = JSON::stringify(root, "\t", false) + "\n";
	if (text == old_text) {
		return;
	}
	Ref<FileAccess> file = FileAccess::open(LAYOUT_PATH, FileAccess::WRITE);
	if (file.is_valid()) {
		file->store_string(text);
	}
}

static bool _is_point(const Variant &p_value) {
	return p_value.get_type() == Variant::ARRAY && Array(p_value).size() == 2;
}

static Label *_row_label(const String &p_text, const Color &p_color = Color(1, 1, 1)) {
	Label *label = memnew(Label);
	label->set_text(p_text);
	label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	label->set_custom_minimum_size(Size2(230, 0) * EDSCALE);
	label->add_theme_color_override("font_color", p_color);
	return label;
}

static void _clear_graph(GraphEdit *p_graph) {
	p_graph->clear_connections();
	for (int i = p_graph->get_child_count() - 1; i >= 0; i--) {
		GraphElement *element = Object::cast_to<GraphElement>(p_graph->get_child(i));
		if (element) {
			p_graph->remove_child(element);
			element->queue_free();
		}
	}
}

// ---------------------------------------------------------------------------
// StudioRmEventGraph

void StudioRmEventGraph::_bind_methods() {
	ADD_SIGNAL(MethodInfo("command_selected", PropertyInfo(Variant::INT, "index")));
	ADD_SIGNAL(MethodInfo("command_activated", PropertyInfo(Variant::INT, "index")));
	ADD_SIGNAL(MethodInfo("command_menu", PropertyInfo(Variant::INT, "index"), PropertyInfo(Variant::VECTOR2, "screen_position")));
	ADD_SIGNAL(MethodInfo("insert_requested", PropertyInfo(Variant::INT, "index")));
}

StudioRmEventGraph::StudioRmEventGraph() {
	set_h_size_flags(SIZE_EXPAND_FILL);
	set_v_size_flags(SIZE_EXPAND_FILL);
	set_custom_minimum_size(Size2(300, 220) * EDSCALE);
	set_right_disconnects(false);
	set_minimap_enabled(false);
	connect("node_selected", callable_mp(this, &StudioRmEventGraph::_node_selected));
}

bool StudioRmEventGraph::_is_block_head(const String &p_cmd) {
	return StudioRmEvents::is_if_head(p_cmd) || p_cmd == "choice" || p_cmd == "random_branch";
}

String StudioRmEventGraph::_cmd(int p_index) const {
	if (p_index < 0 || p_index >= commands.size() || commands[p_index].get_type() != Variant::DICTIONARY) {
		return String();
	}
	return String(Dictionary(commands[p_index]).get("cmd", String()));
}

void StudioRmEventGraph::_clear() {
	_clear_graph(this);
}

// The else / when rows that belong to the block at p_head, and the index of its end.
void StudioRmEventGraph::_scan_markers(int p_head, Vector<int> &r_markers, int &r_end) const {
	int depth = 0;
	r_end = commands.size();
	for (int i = p_head + 1; i < commands.size(); i++) {
		const String cmd = _cmd(i);
		if (_is_block_head(cmd)) {
			depth++;
		} else if (cmd == "end") {
			if (depth == 0) {
				r_end = i;
				return;
			}
			depth--;
		} else if (depth == 0 && (cmd == "else" || cmd == "when")) {
			r_markers.push_back(i);
		}
	}
}

// One card. p_ports (block heads only) are the output ports' names and p_insert_at the command index a "+" on
// that port adds at (-1: none).
GraphNode *StudioRmEventGraph::_make_node(int p_index, int p_depth, const Vector<String> &p_ports, const Vector<int> &p_insert_at) {
	GraphNode *node = memnew(GraphNode);
	node->set_name(vformat("c%d", p_index));
	node->set_meta("index", p_index);
	node->set_title(_cmd(p_index).replace("_", " ").capitalize());
	const Color color = p_index < colors.size() ? colors[p_index] : Color(1, 1, 1);
	node->add_child(_row_label(p_index < labels.size() ? labels[p_index] : _cmd(p_index), color));
	const bool head = !p_ports.is_empty();
	if (head) {
		for (int k = 0; k < p_ports.size(); k++) {
			HBoxContainer *row = memnew(HBoxContainer);
			Label *name = memnew(Label);
			name->set_text(p_ports[k]);
			name->set_h_size_flags(SIZE_EXPAND_FILL);
			name->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_RIGHT);
			name->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
			row->add_child(name);
			Button *plus = memnew(Button);
			plus->set_text("+");
			plus->set_flat(true);
			if (p_insert_at[k] >= 0) {
				plus->set_tooltip_text(TTR("Add a command at the start of this branch."));
				plus->connect(SceneStringName(pressed), callable_mp(this, &StudioRmEventGraph::_insert_pressed).bind(p_insert_at[k]));
			} else {
				plus->set_disabled(true);
				plus->set_tooltip_text(TTR("This block has no such branch row. Add one in the List view."));
			}
			row->add_child(plus);
			node->add_child(row);
		}
	} else {
		Button *plus = memnew(Button);
		plus->set_text(TTR("+ Add after"));
		plus->set_flat(true);
		plus->set_tooltip_text(TTR("Add a command after this one."));
		plus->connect(SceneStringName(pressed), callable_mp(this, &StudioRmEventGraph::_insert_pressed).bind(p_index + 1));
		node->add_child(plus);
	}
	if (head) {
		node->set_slot(0, true, 0, PORT_FLOW, false, 0, PORT_FLOW);
		for (int k = 0; k < p_ports.size(); k++) {
			node->set_slot(k + 1, false, 0, PORT_FLOW, true, 0, k == 0 ? PORT_EXIT : PORT_EVENT);
		}
	} else {
		node->set_slot(0, true, 0, PORT_FLOW, true, 0, PORT_FLOW);
	}
	const String name = node->get_name();
	Vector2 position = Vector2((p_depth + 1) * 340 * EDSCALE, y_cursor);
	if (saved_positions.has(name) && _is_point(saved_positions[name])) {
		const Array point = saved_positions[name];
		position = Vector2(point[0], point[1]);
	}
	node->set_position_offset(position);
	y_cursor += (head ? 90 + 38 * p_ports.size() : 130) * EDSCALE;
	add_child(node);
	node->connect("dragged", callable_mp(this, &StudioRmEventGraph::_node_dragged).bind(node));
	node->connect(SceneStringName(gui_input), callable_mp(this, &StudioRmEventGraph::_node_gui_input).bind(node));
	return node;
}

void StudioRmEventGraph::_connect_tails(const Vector<Tail> &p_tails, const String &p_to) {
	for (const Tail &tail : p_tails) {
		connect_node(tail.node, tail.port, p_to, 0);
	}
}

// Builds the commands from r_i up to an else / when / end of this level. r_tails are the ports the next card
// connects to; r_first is the first card's name (empty for an empty branch).
void StudioRmEventGraph::_build_sequence(int &r_i, int p_depth, Vector<Tail> &r_tails, String &r_first) {
	while (r_i < commands.size()) {
		const String cmd = _cmd(r_i);
		if (cmd == "else" || cmd == "when" || cmd == "end") {
			return;
		}
		String first;
		Vector<Tail> tails;
		if (_is_block_head(cmd)) {
			_build_block(r_i, p_depth, tails, first);
		} else {
			GraphNode *node = _make_node(r_i, p_depth, Vector<String>(), Vector<int>());
			first = node->get_name();
			Tail tail;
			tail.node = first;
			tails.push_back(tail);
			r_i++;
		}
		_connect_tails(r_tails, first);
		if (r_first.is_empty()) {
			r_first = first;
		}
		r_tails = tails;
	}
}

// A block head with one output port per branch (If: True and Else; choice / random: one per `when`), each
// wired to its branch's first card. r_tails come back as the ports the commands after the block follow.
void StudioRmEventGraph::_build_block(int &r_i, int p_depth, Vector<Tail> &r_tails, String &r_first) {
	const int head = r_i;
	const String cmd = _cmd(head);
	Vector<int> markers;
	int end = 0;
	_scan_markers(head, markers, end);
	const bool is_if = StudioRmEvents::is_if_head(cmd);
	Vector<String> ports;
	Vector<int> insert_at;
	if (is_if) {
		ports.push_back(TTR("True"));
		insert_at.push_back(head + 1);
		ports.push_back(TTR("Else"));
		insert_at.push_back(markers.is_empty() ? -1 : markers[0] + 1);
	} else if (markers.is_empty()) {
		ports.push_back(TTR("(no options)"));
		insert_at.push_back(-1);
	} else {
		for (const int marker : markers) {
			ports.push_back(marker < labels.size() ? labels[marker].trim_prefix(": ") : String("when"));
			insert_at.push_back(marker + 1);
		}
	}
	GraphNode *node = _make_node(head, p_depth, ports, insert_at);
	const String name = node->get_name();
	r_first = name;

	Vector<Tail> merge;
	const auto branch = [&](int p_start, int p_port) {
		int i = p_start;
		Vector<Tail> tails;
		String first;
		_build_sequence(i, p_depth + 1, tails, first);
		if (first.is_empty()) { // An empty branch skips straight to what follows the block.
			Tail tail;
			tail.node = name;
			tail.port = p_port;
			merge.push_back(tail);
			return;
		}
		connect_node(name, p_port, first, 0);
		for (const Tail &tail : tails) {
			merge.push_back(tail);
		}
	};
	if (is_if) {
		branch(head + 1, 0);
		if (markers.is_empty()) { // No Else: the Else port skips the body.
			Tail tail;
			tail.node = name;
			tail.port = 1;
			merge.push_back(tail);
		} else {
			branch(markers[0] + 1, 1);
		}
	} else if (markers.is_empty()) {
		Tail tail;
		tail.node = name;
		merge.push_back(tail);
	} else {
		for (int k = 0; k < markers.size(); k++) {
			branch(markers[k] + 1, k);
		}
	}
	r_i = MIN(end + 1, commands.size());
	r_tails = merge;
}

void StudioRmEventGraph::set_commands(const String &p_event_id, const Array &p_commands, const PackedStringArray &p_labels, const PackedColorArray &p_colors) {
	rebuilding = true;
	_clear();
	event_id = p_event_id;
	commands = p_commands;
	labels = p_labels;
	colors = p_colors;
	y_cursor = 0;
	const Dictionary layout = _read_json_file(LAYOUT_PATH);
	const Dictionary events = layout.get("events", Dictionary());
	saved_positions = events.get(event_id, Dictionary());

	GraphNode *start = memnew(GraphNode);
	start->set_name("start");
	start->set_title(TTR("Event Start"));
	start->add_child(_row_label(event_id.is_empty() ? TTR("(unsaved event)") : event_id));
	start->set_slot(0, false, 0, PORT_FLOW, true, 0, PORT_FLOW);
	start->set_position_offset(Vector2(0, 0));
	if (saved_positions.has("start") && _is_point(saved_positions["start"])) {
		const Array point = saved_positions["start"];
		start->set_position_offset(Vector2(point[0], point[1]));
	}
	add_child(start);
	start->connect("dragged", callable_mp(this, &StudioRmEventGraph::_node_dragged).bind(start));

	Vector<Tail> tails;
	Tail start_tail;
	start_tail.node = "start";
	tails.push_back(start_tail);
	int i = 0;
	while (i < commands.size()) {
		String first;
		const int before = i;
		_build_sequence(i, 0, tails, first);
		if (i == before) {
			i++; // A stray else / when / end.
		}
	}
	rebuilding = false;
}

void StudioRmEventGraph::select_command(int p_index) {
	GraphNode *node = Object::cast_to<GraphNode>(get_node_or_null(NodePath(vformat("c%d", p_index))));
	if (!node) {
		return;
	}
	rebuilding = true; // Don't echo the selection back.
	set_selected(node);
	rebuilding = false;
}

void StudioRmEventGraph::_node_selected(Node *p_node) {
	if (rebuilding || !p_node || !p_node->has_meta("index")) {
		return;
	}
	emit_signal("command_selected", int(p_node->get_meta("index")));
}

void StudioRmEventGraph::_node_gui_input(const Ref<InputEvent> &p_event, GraphNode *p_node) {
	Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_null() || !mb->is_pressed() || !p_node->has_meta("index")) {
		return;
	}
	const int index = p_node->get_meta("index");
	if (mb->get_button_index() == MouseButton::LEFT && mb->is_double_click()) {
		emit_signal("command_activated", index);
	} else if (mb->get_button_index() == MouseButton::RIGHT) {
		emit_signal("command_selected", index);
		emit_signal("command_menu", index, Vector2(p_node->get_screen_position() + mb->get_position()));
	}
}

void StudioRmEventGraph::_node_dragged(const Vector2 &p_from, const Vector2 &p_to, GraphNode *p_node) {
	if (event_id.is_empty()) {
		return; // Unsaved events have no ID to key the layout by.
	}
	_store_layout("events", event_id, String(p_node->get_name()), p_to);
}

void StudioRmEventGraph::_insert_pressed(int p_at) {
	emit_signal("insert_requested", p_at);
}

// ---------------------------------------------------------------------------
// StudioRmTopologyGraph

StudioRmTopologyGraph::StudioRmTopologyGraph() {
	HBoxContainer *bar = memnew(HBoxContainer);
	add_child(bar);
	Button *refresh = memnew(Button);
	refresh->set_text(TTRC("Refresh"));
	refresh->connect(SceneStringName(pressed), callable_mp(this, &StudioRmTopologyGraph::_refresh));
	bar->add_child(refresh);
	Button *arrange = memnew(Button);
	arrange->set_text(TTRC("Auto Layout"));
	arrange->connect(SceneStringName(pressed), callable_mp(this, &StudioRmTopologyGraph::_arrange));
	bar->add_child(arrange);
	status_label = memnew(Label);
	status_label->set_h_size_flags(SIZE_EXPAND_FILL);
	status_label->set_clip_text(true);
	bar->add_child(status_label);

	graph = memnew(GraphEdit);
	graph->set_v_size_flags(SIZE_EXPAND_FILL);
	graph->set_h_size_flags(SIZE_EXPAND_FILL);
	graph->set_right_disconnects(true);
	graph->set_minimap_enabled(true);
	graph->connect("connection_request", callable_mp(this, &StudioRmTopologyGraph::_connection_request));
	graph->connect("disconnection_request", callable_mp(this, &StudioRmTopologyGraph::_disconnection_request));
	add_child(graph);

	door_menu = memnew(PopupMenu);
	door_menu->connect("index_pressed", callable_mp(this, &StudioRmTopologyGraph::_door_picked));
	add_child(door_menu);
}

void StudioRmTopologyGraph::_notification(int p_what) {
	if (p_what == NOTIFICATION_VISIBILITY_CHANGED && is_visible_in_tree()) {
		_refresh();
	}
}

void StudioRmTopologyGraph::_set_status(const String &p_text) {
	status_label->set_text(p_text);
	status_label->set_tooltip_text(p_text);
}

int StudioRmTopologyGraph::_area_of_node(const StringName &p_name) {
	const String name = p_name;
	return name.begins_with("a_") ? name.substr(2).to_int() : -1;
}

// The change_area commands of event p_event_id: {event_id, door}. They can be shown but not edited here.
static void _add_event_links(const String &p_event_id, Vector<String> &r_seen, Vector<Dictionary> &r_out) {
	if (p_event_id.is_empty() || r_seen.has(p_event_id)) {
		return;
	}
	r_seen.push_back(p_event_id);
	const Dictionary event = _read_json_file(String(EVENTS_DIR).path_join(p_event_id + ".json"));
	const Array commands = event.get("commands", Array());
	for (int i = 0; i < commands.size(); i++) {
		if (commands[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary command = commands[i];
		if (String(command.get("cmd", "")) == "change_area" && !String(command.get("door_id", "")).is_empty()) {
			Dictionary link;
			link["event_id"] = p_event_id;
			link["door"] = String(command.get("door_id", ""));
			r_out.push_back(link);
		}
	}
}

void StudioRmTopologyGraph::_refresh() {
	_clear_graph(graph);
	areas.clear();
	const Array list = StudioDoors::list_areas();
	for (int i = 0; i < list.size(); i++) {
		const Dictionary entry = list[i];
		AreaInfo info;
		info.kind = entry.get("kind", "scene");
		info.id = entry.get("id", "");
		info.title = entry.get("title", "");
		info.path = entry.get("path", "");
		info.key = info.kind + ":" + info.id;
		info.doors = entry.get("doors", PackedStringArray());
		areas.push_back(info);
	}
	for (int a = 0; a < areas.size(); a++) {
		AreaInfo &info = areas.write[a];
		if (info.path.is_empty()) {
			continue;
		}
		const Dictionary raw = StudioAreas::read(info.path);
		Vector<String> seen_events;
		Vector<Dictionary> event_links;
		const Array objects = raw.get("objects", Array());
		for (int i = 0; i < objects.size(); i++) {
			if (objects[i].get_type() != Variant::DICTIONARY) {
				continue;
			}
			const Dictionary object = objects[i];
			if (String(object.get("kind", "")) != "trigger_3d") {
				continue;
			}
			if (String(object.get("trigger_type", "")) == "exit") {
				Link link;
				link.src_door = object.get("door_id", "");
				link.dest_door = object.get("target_door", "");
				link.label = link.src_door.is_empty() ? String(object.get("name", "exit")) : link.src_door;
				link.editable = !link.src_door.is_empty();
				info.links.push_back(link);
			}
			_add_event_links(object.get("event_id", ""), seen_events, event_links);
		}
		const Array exits = raw.get("exits", Array()); // Older 2D maps.
		for (int i = 0; i < exits.size(); i++) {
			if (exits[i].get_type() != Variant::DICTIONARY) {
				continue;
			}
			const Dictionary exit = exits[i];
			Link link;
			link.src_door = exit.get("id", "");
			link.dest_door = exit.get("target_door", "");
			link.label = link.src_door;
			info.links.push_back(link);
		}
		const Array triggers = raw.get("triggers", Array());
		for (int i = 0; i < triggers.size(); i++) {
			if (triggers[i].get_type() == Variant::DICTIONARY) {
				_add_event_links(Dictionary(triggers[i]).get("event_id", ""), seen_events, event_links);
			}
		}
		for (const Dictionary &event_link : event_links) {
			Link link;
			link.event_id = event_link["event_id"];
			link.dest_door = event_link["door"];
			link.label = vformat(TTR("event %s"), link.event_id);
			link.editable = false;
			info.links.push_back(link);
		}
	}
	for (AreaInfo &info : areas) {
		for (Link &link : info.links) {
			link.dest_area = link.dest_door.is_empty() ? -1 : StudioDoors::find_area_of_door(list, link.dest_door);
		}
	}
	for (int a = 0; a < areas.size(); a++) {
		for (const Link &link : areas[a].links) {
			if (link.dest_area >= 0 && link.dest_area != a) {
				areas.write[link.dest_area].incoming++;
			}
		}
	}

	const Dictionary layout = _read_json_file(LAYOUT_PATH);
	const Dictionary saved = layout.get("topology", Dictionary());
	const Dictionary expedition_file = _read_json_file(EXPEDITIONS_PATH);
	const Dictionary expeditions = expedition_file.get("expeditions", Dictionary());
	const Array expedition_keys = expeditions.keys();

	const auto place = [&](GraphNode *p_node, const String &p_key, const Vector2 &p_default) {
		Vector2 position = p_default;
		if (saved.has(p_key) && _is_point(saved[p_key])) {
			const Array point = saved[p_key];
			position = Vector2(point[0], point[1]);
		}
		p_node->set_position_offset(position);
		p_node->set_meta("layout_key", p_key);
		graph->add_child(p_node);
		p_node->connect("dragged", callable_mp(this, &StudioRmTopologyGraph::_node_dragged).bind(p_node));
	};

	// Area nodes in a grid, to the right of the expedition column.
	const int columns = 4;
	Vector<float> row_height;
	for (int a = 0; a < areas.size(); a++) {
		if (a / columns >= row_height.size()) {
			row_height.push_back(0);
		}
		row_height.write[a / columns] = MAX(row_height[a / columns], 230.0f + 28.0f * areas[a].links.size());
	}
	const String dash = String::utf8("—");
	for (int a = 0; a < areas.size(); a++) {
		const AreaInfo &info = areas[a];
		GraphNode *node = memnew(GraphNode);
		node->set_name(vformat("a_%d", a));
		node->set_title(info.title.is_empty() || info.title == info.id ? info.id : vformat("%s (%s)", info.title, info.id));
		// The expeditions that start in this area give its exploration data.
		PackedStringArray bound_labels;
		Dictionary first_bound;
		for (int e = 0; e < expedition_keys.size(); e++) {
			const Dictionary expedition = expeditions[expedition_keys[e]];
			if (String(expedition.get("area_id", "")) == info.id) {
				bound_labels.push_back(String(expedition.get("label", expedition_keys[e])));
				if (first_bound.is_empty()) {
					first_bound = expedition;
				}
			}
		}
		node->add_child(_row_label(TTR("Exploration Area") + ": " + (bound_labels.is_empty() ? dash : String(", ").join(bound_labels))));
		node->add_child(_row_label(TTR("Default zone") + ": " + (first_bound.is_empty() ? dash : String(first_bound.get("default_zone", "")))));
		node->add_child(_row_label(TTR("Starting AP") + ": " + (first_bound.is_empty() ? dash : String(Variant(first_bound.get("starting_ap", 0))))));
		bool broken = false;
		int outgoing = 0;
		for (const Link &link : info.links) {
			broken = broken || (link.editable && !link.dest_door.is_empty() && link.dest_area < 0);
			outgoing += link.dest_area >= 0 ? 1 : 0;
		}
		String linked_text;
		Color linked_color;
		if (broken) {
			linked_text = TTR("Linked Room: broken link (a target door is missing)");
			linked_color = Color(1, 0.45, 0.45);
		} else if (info.incoming > 0 || outgoing > 0) {
			linked_text = vformat(TTR("Linked Room: yes (%d in, %d out)"), info.incoming, outgoing);
			linked_color = Color(0.55, 0.95, 0.6);
		} else {
			linked_text = TTR("Linked Room: no (isolated)");
			linked_color = Color(1, 0.8, 0.4);
		}
		node->add_child(_row_label(linked_text, linked_color));
		for (const Link &link : info.links) {
			String text = String::utf8(link.editable ? "→ " : "⚡ ") + link.label;
			if (link.dest_area >= 0) {
				text += String::utf8("  ➜ ") + areas[link.dest_area].id;
			} else if (link.dest_door.is_empty()) {
				text += "  " + TTR("(unlinked)");
			} else {
				text += String::utf8("  ➜ ") + link.dest_door + " " + TTR("(missing)");
			}
			Label *row = _row_label(text, link.editable ? PORT_EXIT : PORT_EVENT);
			row->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_RIGHT);
			node->add_child(row);
		}
		node->set_slot(0, true, 0, PORT_FLOW, false, 0, PORT_FLOW);
		for (int k = 0; k < info.links.size(); k++) {
			node->set_slot(4 + k, false, 0, PORT_FLOW, true, 0, info.links[k].editable ? PORT_EXIT : PORT_EVENT);
		}
		float y = 0;
		for (int r = 0; r < a / columns; r++) {
			y += row_height[r] + 40;
		}
		place(node, info.key, Vector2((420 + (a % columns) * 400) * EDSCALE, y * EDSCALE));
	}

	// Expedition nodes in a column on the left, wired to the area they start in.
	for (int e = 0; e < expedition_keys.size(); e++) {
		const String key = expedition_keys[e];
		const Dictionary expedition = expeditions[expedition_keys[e]];
		GraphNode *node = memnew(GraphNode);
		node->set_name(vformat("x_%d", e));
		node->set_title(String(expedition.get("label", key)));
		node->add_child(_row_label(vformat(TTR("%s, start AP %s"), String(expedition.get("mode", "")), String(Variant(expedition.get("starting_ap", 0))))));
		node->add_child(_row_label(vformat(TTR("Zone: %s, starts in the %s"), String(expedition.get("default_zone", "")), String(expedition.get("start_time_block", "")))));
		const String area_id = expedition.get("area_id", "");
		int bound = -1;
		for (int a = 0; a < areas.size() && bound < 0; a++) {
			if (!area_id.is_empty() && areas[a].id == area_id) {
				bound = a;
			}
		}
		String area_text = TTR("Area: (not bound)");
		if (!area_id.is_empty()) {
			area_text = vformat(bound >= 0 ? TTR("Area: %s") : TTR("Area: %s (missing)"), area_id);
		}
		Label *area_row = _row_label(area_text, bound >= 0 ? Color(1, 1, 1) : Color(1, 0.8, 0.4));
		area_row->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_RIGHT);
		node->add_child(area_row);
		node->set_slot(2, false, 0, PORT_FLOW, bound >= 0, 0, PORT_FLOW);
		place(node, "expedition:" + key, Vector2(0, e * 190 * EDSCALE));
		if (bound >= 0) {
			graph->connect_node(node->get_name(), 0, vformat("a_%d", bound), 0);
		}
	}
	for (int a = 0; a < areas.size(); a++) {
		for (int k = 0; k < areas[a].links.size(); k++) {
			if (areas[a].links[k].dest_area >= 0) {
				graph->connect_node(vformat("a_%d", a), k, vformat("a_%d", areas[a].links[k].dest_area), 0);
			}
		}
	}
	loaded_once = true;
	_set_status(vformat(TTR("%d scenes and maps, %d expeditions. Drag a door port onto a room to link it; drag a connection off to unlink."), areas.size(), expedition_keys.size()));
}

void StudioRmTopologyGraph::_arrange() {
	graph->arrange_nodes();
	for (int i = 0; i < graph->get_child_count(); i++) {
		GraphNode *node = Object::cast_to<GraphNode>(graph->get_child(i));
		if (node && node->has_meta("layout_key")) {
			_store_layout("topology", String(), String(node->get_meta("layout_key")), node->get_position_offset());
		}
	}
}

void StudioRmTopologyGraph::_node_dragged(const Vector2 &p_from, const Vector2 &p_to, GraphNode *p_node) {
	_store_layout("topology", String(), String(p_node->get_meta("layout_key")), p_to);
}

void StudioRmTopologyGraph::_connection_request(const StringName &p_from, int p_from_port, const StringName &p_to, int p_to_port) {
	const int from = _area_of_node(p_from);
	const int to = _area_of_node(p_to);
	if (from < 0 || to < 0 || from >= areas.size() || to >= areas.size() || p_from_port < 0 || p_from_port >= areas[from].links.size()) {
		_set_status(TTR("Only a door port can be wired to a room. An expedition's area is set in the Exploration tab."));
		return;
	}
	const Link &link = areas[from].links[p_from_port];
	if (!link.editable) {
		_set_status(vformat(TTR("Event %s's Change Area command is edited in the Events tab."), link.event_id));
		return;
	}
	const PackedStringArray &doors = areas[to].doors;
	if (doors.is_empty()) {
		_set_status(vformat(TTR("%s has no doors to link to. Add an exit trigger there first."), areas[to].id));
		return;
	}
	if (doors.size() == 1) {
		_apply_link(from, link.src_door, doors[0]);
		return;
	}
	pending_from_area = from;
	pending_from_port = p_from_port;
	pending_to_area = to;
	door_menu->clear();
	for (const String &door : doors) {
		door_menu->add_item(door);
	}
	door_menu->set_title(vformat(TTR("Link to a door in %s"), areas[to].id));
	door_menu->popup(Rect2i(Point2i(get_screen_position() + get_local_mouse_position()), Size2i()));
}

void StudioRmTopologyGraph::_door_picked(int p_index) {
	if (pending_from_area < 0 || pending_to_area < 0 || pending_from_area >= areas.size() || pending_to_area >= areas.size()) {
		return;
	}
	const Vector<Link> &links = areas[pending_from_area].links;
	if (pending_from_port < 0 || pending_from_port >= links.size() || p_index < 0 || p_index >= areas[pending_to_area].doors.size()) {
		return;
	}
	_apply_link(pending_from_area, links[pending_from_port].src_door, areas[pending_to_area].doors[p_index]);
}

void StudioRmTopologyGraph::_disconnection_request(const StringName &p_from, int p_from_port, const StringName &p_to, int p_to_port) {
	const int from = _area_of_node(p_from);
	if (from < 0 || from >= areas.size() || p_from_port < 0 || p_from_port >= areas[from].links.size()) {
		return;
	}
	const Link &link = areas[from].links[p_from_port];
	if (!link.editable) {
		_set_status(vformat(TTR("Event %s's Change Area command is edited in the Events tab."), link.event_id));
		return;
	}
	_apply_link(from, link.src_door, String());
}

// Sets (or, with an empty p_dest_door, clears) target_door on the exit whose own Door ID is p_src_door.
void StudioRmTopologyGraph::_apply_link(int p_area, const String &p_src_door, const String &p_dest_door) {
	const AreaInfo info = areas[p_area]; // A copy: _refresh() below rebuilds the list.
	Dictionary raw = StudioAreas::read(info.path);
	bool found = false;
	const Array objects = raw.get("objects", Array());
	for (int i = 0; i < objects.size(); i++) {
		if (objects[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary object = objects[i]; // Shared, so this edits raw.
		if (String(object.get("kind", "")) == "trigger_3d" && String(object.get("door_id", "")) == p_src_door && String(object.get("trigger_type", "")) == "exit") {
			object["target_door"] = p_dest_door;
			found = true;
		}
	}
	const Array exits = raw.get("exits", Array());
	for (int i = 0; i < exits.size(); i++) {
		if (exits[i].get_type() == Variant::DICTIONARY && String(Dictionary(exits[i]).get("id", "")) == p_src_door) {
			Dictionary exit = exits[i];
			exit["target_door"] = p_dest_door;
			found = true;
		}
	}
	if (!found) {
		_set_status(vformat(TTR("Door %s wasn't found in %s."), p_src_door, info.path));
		return;
	}
	if (StudioAreas::write(info.path, raw) != OK) {
		_set_status(vformat(TTR("Couldn't write %s."), info.path));
		return;
	}
	_refresh();
	_set_status(p_dest_door.is_empty() ? vformat(TTR("Unlinked door %s in %s. Reopen the area in its tab if it was open."), p_src_door, info.id) : vformat(TTR("Linked door %s in %s to %s. Reopen the area in its tab if it was open."), p_src_door, info.id, p_dest_door));
}
