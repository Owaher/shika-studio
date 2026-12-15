/**************************************************************************/
/*  studio_rm_flow_graph.h                                              */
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

// rm-studio branch only (Reality's Mirage). Never port this file to main, which stays game-agnostic.

#include "scene/gui/box_container.h"
#include "scene/gui/graph_edit.h"

class Button;
class GraphNode;
class Label;
class PopupMenu;

// The event card graph (Studio > Events > List | Graph, see STUDIO_SPEC.md, "RM flow graphs"). It shows an open
// event's command array as connected GraphNode cards: if / rm_if_condition blocks get True and Else output
// ports, choice and random_branch blocks one port per `when`, and the commands of each branch follow their
// port. The graph is a view of the command array: edits go back through the Events page (signals below), which
// changes the array and rebuilds the graph. Card positions persist in res://data/rm_flow_layout.json.
class StudioRmEventGraph : public GraphEdit {
	GDCLASS(StudioRmEventGraph, GraphEdit);

	struct Tail {
		String node;
		int port = 0;
	};

	String event_id;
	Array commands;
	PackedStringArray labels; // The List view's text per command.
	PackedColorArray colors;
	Dictionary saved_positions; // Node name -> [x, y] for this event.
	float y_cursor = 0;
	bool rebuilding = false;

	static bool _is_block_head(const String &p_cmd);
	String _cmd(int p_index) const;
	void _clear();
	void _scan_markers(int p_head, Vector<int> &r_markers, int &r_end) const;
	GraphNode *_make_node(int p_index, int p_depth, const Vector<String> &p_ports, const Vector<int> &p_insert_at);
	void _connect_tails(const Vector<Tail> &p_tails, const String &p_to);
	void _build_sequence(int &r_i, int p_depth, Vector<Tail> &r_tails, String &r_first);
	void _build_block(int &r_i, int p_depth, Vector<Tail> &r_tails, String &r_first);
	void _node_selected(Node *p_node);
	void _node_gui_input(const Ref<InputEvent> &p_event, GraphNode *p_node);
	void _node_dragged(const Vector2 &p_from, const Vector2 &p_to, GraphNode *p_node);
	void _insert_pressed(int p_at);

protected:
	static void _bind_methods();

public:
	// p_labels and p_colors have one entry per command (the List view's row text and color).
	void set_commands(const String &p_event_id, const Array &p_commands, const PackedStringArray &p_labels, const PackedColorArray &p_colors);
	void select_command(int p_index);

	StudioRmEventGraph();
};

// Studio > Database > RM Systems > Topology Graph: every scene and map as a node (its exploration area, default
// temperature zone, starting AP and Linked Room status), with output ports for its exit doors and the
// change_area commands of its triggers' events, wired to the rooms they lead to. Dragging a door port onto a room
// links it (writes that exit's target_door); removing a connection clears it. Expeditions are drawn from
// res://data/rm_expeditions.json and wired to the area they start in (edited in the Exploration tab).
class StudioRmTopologyGraph : public VBoxContainer {
	GDCLASS(StudioRmTopologyGraph, VBoxContainer);

	struct Link {
		String label;
		String src_door; // The exit's own Door ID (editable links only).
		String dest_door; // The door it leads to.
		String event_id; // Set for change_area links.
		int dest_area = -1;
		bool editable = true;
	};
	struct AreaInfo {
		String key; // "scene:<id>" or "map:<id>": the layout key.
		String path;
		String kind;
		String id;
		String title;
		PackedStringArray doors;
		Vector<Link> links;
		int incoming = 0;
	};

	GraphEdit *graph = nullptr;
	Label *status_label = nullptr;
	PopupMenu *door_menu = nullptr;
	Vector<AreaInfo> areas;
	int pending_from_area = -1;
	int pending_from_port = -1;
	int pending_to_area = -1;
	bool loaded_once = false;

	void _refresh();
	void _arrange();
	void _set_status(const String &p_text);
	void _connection_request(const StringName &p_from, int p_from_port, const StringName &p_to, int p_to_port);
	void _disconnection_request(const StringName &p_from, int p_from_port, const StringName &p_to, int p_to_port);
	void _door_picked(int p_index);
	void _apply_link(int p_area, const String &p_src_door, const String &p_dest_door);
	void _node_dragged(const Vector2 &p_from, const Vector2 &p_to, GraphNode *p_node);
	static int _area_of_node(const StringName &p_name);

protected:
	void _notification(int p_what);

public:
	StudioRmTopologyGraph();
};
