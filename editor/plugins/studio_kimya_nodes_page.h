/**************************************************************************/
/*  studio_kimya_nodes_page.h                                             */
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

#include "core/templates/hash_map.h"
#include "core/variant/typed_array.h"
#include "editor/plugins/studio_gizmo_3d.h"
#include "editor/plugins/studio_kimya_graph.h"
#include "scene/gui/box_container.h"

class AspectRatioContainer;
class EditorFileDialog;
class StudioKimyaRigEditor;
class Button;
class GraphEdit;
class HSlider;
class Label;
class MenuButton;
class OptionButton;
class PopupMenu;
class SpinBox;
class StudioPropViewport;

// The Nodes page's curve editor: the selected parameter's keys over the shot, one line per component.
// Click a key to select it and drag it (time and value); click elsewhere to move the playhead.
class StudioKimyaCurveView : public Control {
	GDCLASS(StudioKimyaCurveView, Control);

	Array keys;
	double duration = 5.0;
	double time = 0.0;
	int selected = -1;
	int component = -1; // -1 draws every component.
	int drag_key = -1;
	int drag_component = 0;
	double value_min = 0.0;
	double value_max = 1.0;
	Callable select_callback; // (index)
	Callable seek_callback; // (seconds)
	Callable move_callback; // (index, seconds, component, value)

	void _update_range();
	Vector2 _point(double p_time, double p_value) const;
	double _key_component(int p_key, int p_component) const;
	int _component_count() const;

protected:
	void _notification(int p_what);

public:
	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	void set_curve(const Array &p_keys, double p_duration, double p_time, int p_selected, int p_component);
	void set_callbacks(const Callable &p_select, const Callable &p_seek, const Callable &p_move);

	StudioKimyaCurveView();
};

// Kimya > Nodes (see KIMYA_SPEC.md, "Nodes page"): a shot's node graph, its inspector and curve editor, and a
// live 16:9 viewer of the Render node's scene with the shared gizmo. Saved through Save All.
class StudioKimyaNodesPage : public VBoxContainer, public StudioGizmo3D::Host {
	GDCLASS(StudioKimyaNodesPage, VBoxContainer);

	Dictionary shot;
	String shot_path;
	bool dirty = false;
	Callable dirty_callback;
	String installment_id;
	String selected_id;
	double time = 0.0; // Always a whole frame: frame / fps.
	double play_clock = 0.0;
	bool playing = false;
	double fps = 12.0;
	StudioKimyaGraph::Build live;
	bool inspector_queued = false;
	Vector2 add_position;
	String curve_param;
	int curve_component = -1;
	int selected_key = -1;
	HashMap<String, Button *> key_buttons; // Inspector key toggles, by parameter.

	// Toolbar.
	OptionButton *shot_option = nullptr;
	Button *save_button = nullptr;
	SpinBox *duration_spin = nullptr;
	MenuButton *add_node_button = nullptr;
	Button *mode_buttons[3] = {}; // Move, Rotate, Scale.
	Button *auto_key_button = nullptr;
	Button *camera_view_button = nullptr;
	Button *play_button = nullptr;
	HSlider *scrubber = nullptr;
	Label *time_label = nullptr;
	Button *curves_button = nullptr;
	Label *status_label = nullptr;

	// Workspace.
	GraphEdit *graph = nullptr;
	PopupMenu *graph_menu = nullptr;
	VBoxContainer *inspector = nullptr;
	VBoxContainer *curve_drawer = nullptr;
	OptionButton *curve_param_option = nullptr;
	OptionButton *curve_component_option = nullptr;
	StudioKimyaCurveView *curve_view = nullptr;
	SpinBox *key_time_spin = nullptr;
	OptionButton *key_interp_option = nullptr;
	Button *delete_key_button = nullptr;
	AspectRatioContainer *viewer_frame = nullptr;
	StudioPropViewport *viewport = nullptr;
	StudioGizmo3D gizmo;

	// Shots.
	void _refresh_project();
	void _refresh_shot_list();
	void _shot_selected(int p_index);
	void _load_shot(const String &p_path);
	void _new_shot();
	bool _save_shot(String &r_summary);
	void _save_pressed();
	void _set_dirty();
	void _duration_changed(double p_value);

	// Graph.
	Dictionary _node(const String &p_id) const;
	void _add_node(int p_type_index);
	void _add_menu_about_to_popup();
	void _graph_popup_request(const Vector2 &p_position);
	void _rebuild_graph();
	String _node_summary(const Dictionary &p_node) const;
	void _connection_request(const String &p_from, int p_from_port, const String &p_to, int p_to_port);
	void _disconnection_request(const String &p_from, int p_from_port, const String &p_to, int p_to_port);
	void _node_selected(Object *p_node);
	void _node_dragged(const Vector2 &p_from, const Vector2 &p_to, const String &p_id);
	void _delete_nodes_request(const TypedArray<StringName> &p_nodes);
	void _select(const String &p_id);
	void _graph_changed(); // Graph, scene, inspector and curves after a structural edit.

	// Live scene and time.
	void _rebuild_scene();
	void _apply_time();
	void _seek(double p_time);
	void _play_pressed();
	void _stop_pressed();
	void _scrubber_changed(double p_value);
	void _update_time_ui();
	void _camera_view_toggled(bool p_pressed);

	// Inspector. A scope names what a field edits: "node", "param", "mod:<index>" or "move:<index>".
	void _queue_inspector();
	void _rebuild_inspector();
	PackedStringArray _choices_for(const String &p_key, const Dictionary &p_node, const Dictionary &p_owner) const;
	void _add_field(Control *p_parent, const String &p_scope, const String &p_key, const Variant &p_value, const Dictionary &p_node, const Dictionary &p_owner, bool p_keyable);
	Variant _base_value(const Dictionary &p_node, const String &p_param) const;
	Variant _scope_value(const String &p_scope, const String &p_key) const;
	void _field_number(double p_value, const String &p_scope, const String &p_key, int p_component);
	void _field_bool(bool p_value, const String &p_scope, const String &p_key);
	void _field_color(const Color &p_value, const String &p_scope, const String &p_key);
	void _field_text(const String &p_value, const String &p_scope, const String &p_key);
	void _field_choice(int p_index, Object *p_option, const String &p_scope, const String &p_key);
	void _write_value(const String &p_scope, const String &p_key, const Variant &p_value);
	void _key_toggled(bool p_pressed, const String &p_param);
	void _refresh_key_buttons();
	void _add_modifier(int p_type_index);
	void _remove_modifier(int p_index);
	void _add_camera_move();
	void _remove_camera_move(int p_index);

	// Kimya Phase 3: puppet rigs and lyric / subtitle cues.
	StudioKimyaRigEditor *rig_editor = nullptr;
	EditorFileDialog *lyrics_dialog = nullptr;
	void _edit_rig_pressed();
	void _rig_saved(const String &p_puppet_id);
	void _import_lyrics_pressed();
	void _lyrics_selected(const String &p_path);
	void _clear_cues();

	// Curves.
	void _curves_toggled(bool p_pressed);
	void _refresh_curves();
	void _curve_param_selected(int p_index);
	void _curve_component_selected(int p_index);
	void _curve_key_selected(int p_index);
	void _curve_seek(double p_time);
	void _curve_key_moved(int p_index, double p_time, int p_component, double p_value);
	void _key_time_changed(double p_value);
	void _key_interp_selected(int p_index);
	void _delete_key();
	Array _curve_keys() const;

	// Viewer.
	Node3D *_selected_holder() const;
	void _viewport_input(const Ref<InputEvent> &p_event);
	void _mode_pressed(int p_mode);

protected:
	void _notification(int p_what);

public:
	virtual StudioGizmo3D::State gizmo_get_state() const override;
	virtual void gizmo_set_state(const StudioGizmo3D::State &p_state) override;
	virtual void gizmo_drag_begin() override {}

	void set_installment_id(const String &p_id) { installment_id = p_id; }
	void set_dirty_callback(const Callable &p_callback) { dirty_callback = p_callback; }
	bool has_unsaved_changes() const { return dirty; }
	bool save_if_dirty(String &r_summary);

	StudioKimyaNodesPage();
};
